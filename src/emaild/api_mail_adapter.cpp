#include "api_mail_adapter.h"

#include <QCryptographicHash>
#include <QDeadlineTimer>
#include <QEventLoop>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QSet>
#include <QTimer>
#include <QUrlQuery>
#include <QtEndian>

#ifdef signals
#undef signals
#endif
#include <camel/camel.h>

#include <algorithm>
#include <limits>
#include <memory>
#include <utility>

namespace HyprShelld::Emaild {
namespace {

using namespace Qt::StringLiterals;
using Status = ImapSyncStatus;
using Role = ImapSpecialUse;

constexpr qsizetype maxFolders = 512;
constexpr qsizetype maxReply = 4 * 1024 * 1024;
constexpr qsizetype maxHeader = 8192;
constexpr auto gmailBase = "https://gmail.googleapis.com/gmail/v1/users/me/";
constexpr auto graphBase = "https://graph.microsoft.com/v1.0/me/mailFolders";
constexpr auto coreScope = "urn:ietf:params:jmap:core";
constexpr auto mailScope = "urn:ietf:params:jmap:mail";

bool identifier(QStringView id, qsizetype maximum = 1024) {
  return !id.isEmpty() && id.size() <= maximum &&
         std::ranges::all_of(
             id, [](QChar c) { return c.unicode() > 32 && c.unicode() < 127; });
}

// One native message can be filed under multiple labels. Preserve its identity
// across moves and label changes without publishing provider IDs to the UI.
quint64 messageUid(const QString &id) {
  const auto hash =
      QCryptographicHash::hash(id.toUtf8(), QCryptographicHash::Sha256);
  const auto uid = qFromBigEndian<quint64>(hash.constData()) &
                   quint64(std::numeric_limits<qint64>::max());
  return uid ? uid : 1;
}

QString line(QString value) {
  for (auto &c : value) {
    if (c.category() == QChar::Other_Control || c == QChar::LineSeparator ||
        c == QChar::ParagraphSeparator)
      c = u' ';
  }
  return value.trimmed();
}

QString decodedHeader(const QString &text) {
  if (!text.contains(u"=?"))
    return line(text);
  const auto bytes = text.toUtf8();
  std::unique_ptr<char, decltype(&g_free)> decoded(
      camel_header_decode_string(bytes.constData(), "UTF-8"), g_free);
  return line(decoded ? QString::fromUtf8(decoded.get()) : text);
}

bool parseTime(const QJsonValue &value, ImapEnvelopeMetadata &message) {
  const auto time = QDateTime::fromString(value.toString(), Qt::ISODateWithMs);
  if (!time.isValid() || time.timeSpec() == Qt::LocalTime)
    return false;
  message.internalDateUtcMs = std::max<qint64>(0, time.toMSecsSinceEpoch());
  return true;
}

QString address(const QJsonValue &value, bool graph) {
  const auto record =
      graph ? value[u"emailAddress"].toObject() : value.toObject();
  const auto name = line(record[u"name"_s].toString());
  const auto email = line(record[graph ? u"address"_s : u"email"_s].toString());
  if (name.isEmpty() || name == email)
    return email;
  return email.isEmpty() ? name : name + u" <" + email + u'>';
}

bool recipients(const QJsonValue &values, bool graph,
                ImapEnvelopeMetadata &message) {
  if (values.isNull() || values.isUndefined())
    return true;
  if (!values.isArray() || values.toArray().size() > 256)
    return false;
  for (const auto &item : values.toArray()) {
    const auto text = address(item, graph);
    if (text.isEmpty() || text.size() > maxHeader)
      return false;
    if (!message.recipients.contains(text))
      message.recipients.append(text);
  }
  return message.recipients.size() <= 256;
}

Role standardRole(QStringView name) {
  if (name == u"inbox")
    return Role::Inbox;
  if (name == u"sent")
    return Role::Sent;
  if (name == u"trash")
    return Role::Trash;
  if (name == u"drafts")
    return Role::Drafts;
  if (name == u"archive")
    return Role::Archive;
  if (name == u"junk")
    return Role::Junk;
  if (name == u"all")
    return Role::All;
  if (name == u"flagged")
    return Role::Flagged;
  return Role::None;
}

class Operation final {
public:
  Operation(const ApiMailAdapter::Transport &transport, const QByteArray &token,
            const ImapPageRequest &request, GCancellable *cancel)
      : transport_(transport), token_(token), request_(request),
        cancel_(cancel), limit_(std::min<int>(request.maximumMessages, 50)) {}

  ImapSyncResult run(const QString &kind, const QString &account);

private:
  bool cancelled() const {
    return cancel_ && g_cancellable_is_cancelled(cancel_);
  }

  ApiMailAdapter::Response download(const QNetworkRequest &request,
                                    const QByteArray &body);
  QJsonObject fetch(const QUrl &url, const QByteArray &body = {},
                    bool *missing = nullptr);
  bool appendFolder(ImapFolderMetadata folder);
  bool appendMessage(const QString &id, ImapEnvelopeMetadata message);
  bool select();
  bool gmail();
  bool graph();
  bool fastmail(const QString &account);
  QJsonObject jmap(const QUrl &url, const QString &account,
                   const QString &method, QJsonObject arguments);

  const ApiMailAdapter::Transport &transport_;
  const QByteArray &token_;
  const ImapPageRequest &request_;
  GCancellable *cancel_;
  const int limit_;
  QString host_;
  std::unique_ptr<QNetworkAccessManager> network_;
  QDeadlineTimer deadline_{22000};
  int remainingRequests_ = 96;
  qsizetype remainingBytes_ = 16 * 1024 * 1024;
  Status failure_ = Status::MalformedResponse;
  ImapSyncResult result_;
  QSet<QString> folderIds_;
  QSet<quint64> uids_;
};

ApiMailAdapter::Response Operation::download(const QNetworkRequest &request,
                                             const QByteArray &body) {
  if (!network_)
    network_ = std::make_unique<QNetworkAccessManager>();
  std::unique_ptr<QNetworkReply> reply(
      body.isEmpty() ? network_->get(request) : network_->post(request, body));
  QEventLoop loop;
  QTimer check;
  QByteArray bytes;
  reply->setReadBufferSize(maxReply + 1);
  auto drain = [&] {
    bytes += reply->read(maxReply + 1 - bytes.size());
    if (bytes.size() > maxReply || bytes.size() > remainingBytes_) {
      failure_ = Status::BoundsExceeded;
      reply->abort();
    }
  };
  QObject::connect(reply.get(), &QNetworkReply::readyRead, &loop, drain);
  QObject::connect(reply.get(), &QNetworkReply::finished, &loop,
                   &QEventLoop::quit);
  QObject::connect(&check, &QTimer::timeout, &loop, [&] {
    if (cancelled() || deadline_.hasExpired())
      reply->abort();
  });
  check.start(50);
  if (!reply->isFinished())
    loop.exec();
  if (reply->isOpen())
    drain();
  const int status =
      reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
  if (reply->error() != QNetworkReply::NoError && status < 400) {
    if (failure_ != Status::BoundsExceeded) {
      if (reply->error() == QNetworkReply::SslHandshakeFailedError)
        failure_ = Status::TlsFailed;
      else if (reply->error() == QNetworkReply::TimeoutError)
        failure_ = Status::TimedOut;
      else
        failure_ = Status::Offline;
    }
    return {};
  }
  return {status, std::move(bytes)};
}

QJsonObject Operation::fetch(const QUrl &url, const QByteArray &body,
                             bool *missing) {
  if (cancelled() || deadline_.hasExpired())
    return {};
  if (!url.isValid() || url.scheme() != u"https" || url.hasFragment() ||
      url.authority() != host_)
    return {};
  if (remainingRequests_-- <= 0) {
    failure_ = Status::BoundsExceeded;
    return {};
  }
  QNetworkRequest request(url);
  request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                       QNetworkRequest::ManualRedirectPolicy);
  request.setAttribute(QNetworkRequest::CookieLoadControlAttribute,
                       QNetworkRequest::Manual);
  request.setAttribute(QNetworkRequest::CookieSaveControlAttribute,
                       QNetworkRequest::Manual);
  request.setAttribute(QNetworkRequest::AuthenticationReuseAttribute,
                       QNetworkRequest::Manual);
  request.setAttribute(QNetworkRequest::CacheSaveControlAttribute, false);
  request.setTransferTimeout(10000);
  request.setRawHeader("Accept", "application/json");
  request.setRawHeader("Authorization", "Bearer " + token_);
  if (!body.isEmpty())
    request.setHeader(QNetworkRequest::ContentTypeHeader,
                      u"application/json"_s);
  if (url.host() == u"graph.microsoft.com")
    request.setRawHeader("Prefer", "IdType=\"ImmutableId\"");
  const auto response =
      transport_ ? transport_(request, body) : download(request, body);
  if (response.status != 200) {
    if (missing && response.status == 404)
      *missing = true;
    else if (response.status == 401 || response.status == 403)
      failure_ = Status::AuthenticationRejected;
    else if (response.status == 429 || response.status >= 500)
      failure_ = Status::Offline;
    else if (response.status)
      failure_ = Status::ProtocolError;
    return {};
  }
  if (response.body.size() > maxReply ||
      response.body.size() > remainingBytes_) {
    failure_ = Status::BoundsExceeded;
    return {};
  }
  remainingBytes_ -= response.body.size();
  return QJsonDocument::fromJson(response.body).object();
}

bool Operation::appendFolder(ImapFolderMetadata folder) {
  if (result_.folders.size() >= maxFolders) {
    failure_ = Status::BoundsExceeded;
    return false;
  }
  if (!identifier(folder.serverIdentity) ||
      folderIds_.contains(folder.serverIdentity) ||
      folder.displayName.isEmpty() || folder.displayName.size() > 1024 ||
      (folder.totalMessages && folder.unreadMessages &&
       *folder.unreadMessages > *folder.totalMessages))
    return false;
  folderIds_.insert(folder.serverIdentity);
  folder.uidValidity = 1;
  folder.delimiter = u"/"_s;
  result_.folders.append(std::move(folder));
  return true;
}

bool Operation::appendMessage(const QString &id, ImapEnvelopeMetadata message) {
  message.uid = messageUid(id);
  if (!identifier(id) || uids_.contains(message.uid) ||
      message.subject.size() > maxHeader || message.sender.size() > maxHeader ||
      message.rfcMessageId.size() > maxHeader ||
      message.rfcSize > (quint64{1} << 40U) ||
      result_.messages.size() >= limit_)
    return false;
  uids_.insert(message.uid);
  result_.messages.append(std::move(message));
  return true;
}

bool Operation::select() {
  if (request_.inventoryOnly)
    return false;
  for (const auto &folder : std::as_const(result_.folders)) {
    if (folder.selectable &&
        (request_.role.isEmpty()
             ? folder.serverIdentity == request_.folderServerIdentity
             : folder.specialUse == standardRole(request_.role))) {
      result_.selectedFolder = folder;
      return true;
    }
  }
  result_.status = Status::FolderUnavailable;
  return false;
}

bool Operation::gmail() {
  const QJsonValue labels =
      fetch(QUrl(QString::fromLatin1(gmailBase) + u"labels"))[u"labels"_s];
  if (!labels.isArray() || labels.toArray().isEmpty())
    return false;
  for (const auto &label : labels.toArray()) {
    ImapFolderMetadata folder;
    folder.serverIdentity = label[u"id"].toString();
    folder.displayName = line(label[u"name"].toString());
    folder.subscribed =
        label[u"labelListVisibility"].toString() != u"labelHide";
    const auto id = folder.serverIdentity;
    if (id == u"DRAFT")
      folder.specialUse = Role::Drafts;
    else if (id == u"SPAM")
      folder.specialUse = Role::Junk;
    else if (id == u"STARRED")
      folder.specialUse = Role::Flagged;
    else
      folder.specialUse = standardRole(id.toLower());
    if (!appendFolder(std::move(folder)))
      return false;
  }
  if (!select())
    return true;

  const auto &folder = *result_.selectedFolder;
  auto listUrl =
      QString::fromLatin1(gmailBase) + u"messages?maxResults=" +
      QString::number(limit_) + u"&labelIds=" +
      QString::fromLatin1(QUrl::toPercentEncoding(folder.serverIdentity));
  if (folder.specialUse == Role::Junk || folder.specialUse == Role::Trash)
    listUrl += u"&includeSpamTrash=true";
  if (!request_.pageToken.isEmpty())
    listUrl += u"&pageToken=" +
               QString::fromLatin1(QUrl::toPercentEncoding(request_.pageToken));
  const auto page = fetch(QUrl(listUrl));
  if (!page[u"messages"].isArray() &&
      !(page[u"messages"].isUndefined() &&
        page[u"resultSizeEstimate"].toInteger(-1) == 0))
    return false;
  const auto ids = page[u"messages"].toArray();
  if (ids.size() > limit_ || (!page[u"nextPageToken"].isUndefined() &&
                              !page[u"nextPageToken"].isString()))
    return false;
  result_.nextPageToken = page[u"nextPageToken"].toString();
  for (const auto &entry : ids) {
    const auto id = entry[u"id"].toString();
    if (!identifier(id) || id == u"." || id == u"..")
      return false;
    const auto url =
        QString::fromLatin1(gmailBase) + u"messages/" +
        QString::fromLatin1(QUrl::toPercentEncoding(id)) +
        u"?format=metadata&fields=id,labelIds,internalDate,sizeEstimate,"
        u"payload/headers"
        "&metadataHeaders=From&metadataHeaders=To&metadataHeaders=Cc"
        "&metadataHeaders=Subject&metadataHeaders=Message-ID&metadataHeaders="
        "Date";
    const auto item = fetch(QUrl(url));
    const auto headers = item[u"payload"][u"headers"];
    if (item[u"id"].toString() != id || !headers.isArray() ||
        !item[u"labelIds"].isArray() || headers.toArray().size() > 256)
      return false;
    const auto tags = item[u"labelIds"].toArray();
    if (!tags.contains(folder.serverIdentity))
      continue; // Moved between list and get.
    ImapEnvelopeMetadata message;
    bool haveDate = false;
    message.internalDateUtcMs =
        item[u"internalDate"].toString().toLongLong(&haveDate);
    message.rfcSize = item[u"sizeEstimate"].toInteger(0);
    if (!tags.contains("UNREAD"))
      message.systemFlags |= ImapMessageSeen;
    if (tags.contains("STARRED"))
      message.systemFlags |= ImapMessageFlagged;
    if (tags.contains("DRAFT"))
      message.systemFlags |= ImapMessageDraft;
    for (const auto &header : headers.toArray()) {
      const auto name = header[u"name"].toString().toLower();
      const auto raw = header[u"value"].toString();
      if (name.isEmpty() || !header[u"value"].isString() ||
          raw.size() > maxHeader)
        return false;
      const auto value = decodedHeader(raw);
      if (value.size() > maxHeader)
        return false;
      if (name == u"from")
        message.sender = value;
      else if (name == u"subject")
        message.subject = value;
      else if (name == u"message-id")
        message.rfcMessageId = value;
      else if ((name == u"to" || name == u"cc") && !value.isEmpty())
        message.recipients.append(value);
      else if (name == u"date" && !haveDate) {
        const auto date = QDateTime::fromString(value, Qt::RFC2822Date);
        if (date.isValid())
          message.internalDateUtcMs = date.toMSecsSinceEpoch();
      }
    }
    message.internalDateUtcMs = std::max<qint64>(0, message.internalDateUtcMs);
    if (!appendMessage(id, std::move(message)))
      return false;
  }
  return true;
}

// Follow Graph's opaque paging URL only for the exact same collection and
// field projection. A saved cursor cannot introduce another route or request
// message bodies, extended properties or attachment expansions.
bool graphPage(const QUrl &initial, const QString &token, QUrl &url) {
  url = QUrl(token, QUrl::StrictMode);
  if (!identifier(token, 3072) || !url.isValid() || url.hasFragment() ||
      url.scheme() != initial.scheme() ||
      url.authority() != initial.authority() ||
      url.path(QUrl::FullyEncoded) != initial.path(QUrl::FullyEncoded))
    return false;
  const QUrlQuery expected(initial);
  QSet<QString> seen;
  for (const auto &[key, value] :
       QUrlQuery(url).queryItems(QUrl::FullyDecoded)) {
    if (seen.contains(key))
      return false;
    seen.insert(key);
    if (key == u"$skip" || key == u"$skiptoken")
      continue;
    auto decoded = value;
    if (key == u"$orderby")
      decoded.replace(u'+', u' ');
    if (!expected.hasQueryItem(key) ||
        expected.queryItemValue(key, QUrl::FullyDecoded) != decoded)
      return false;
  }
  return seen.contains(u"$select"_s) &&
         (seen.contains(u"$skip"_s) || seen.contains(u"$skiptoken"_s));
}

bool Operation::graph() {
  const auto base = QString::fromLatin1(graphBase);
  // Display names are localized. Resolve the well-known folders to IDs
  // instead of comparing the user's folder names with English strings.
  QHash<QString, Role> roles;
  const std::pair<QString, Role> wellKnown[] = {
      {u"inbox"_s, Role::Inbox},        {u"sentitems"_s, Role::Sent},
      {u"deleteditems"_s, Role::Trash}, {u"drafts"_s, Role::Drafts},
      {u"archive"_s, Role::Archive},    {u"junkemail"_s, Role::Junk}};
  for (const auto &[name, role] : wellKnown) {
    // Optional default folders such as Archive may not exist yet.
    bool missing = false;
    const auto entry =
        fetch(QUrl(base + u'/' + name + u"?$select=id"), {}, &missing);
    if (missing)
      continue;
    const auto id = entry[u"id"].toString();
    if (!identifier(id) || roles.contains(id))
      return false;
    roles.insert(id, role);
  }
  QList<QPair<QString, QString>> pending{{base, {}}};
  while (!pending.isEmpty()) {
    const auto [path, parent] = pending.takeFirst();
    const auto initial =
        QUrl(path + u"?$top=100&$select=id,displayName,childFolderCount,"
                    u"totalItemCount,unreadItemCount");
    QUrl url = initial;
    QSet<QUrl> visited;
    while (true) {
      if (visited.contains(url))
        return false;
      visited.insert(url);
      const auto page = fetch(url);
      if (!page[u"value"].isArray())
        return false;
      for (const auto &item : page[u"value"].toArray()) {
        ImapFolderMetadata folder;
        const auto id = item[u"id"].toString();
        const auto label = line(item[u"displayName"].toString());
        const auto children = item[u"childFolderCount"].toInteger(-1);
        if (id == u"." || id == u".." || label.isEmpty() || children < 0)
          return false;
        folder.serverIdentity = id;
        folder.displayName = parent + label;
        folder.specialUse = roles.value(id, Role::None);
        folder.subscribed = true;
        if (item[u"totalItemCount"].toInteger(-1) >= 0)
          folder.totalMessages = item[u"totalItemCount"].toInteger();
        if (item[u"unreadItemCount"].toInteger(-1) >= 0)
          folder.unreadMessages = item[u"unreadItemCount"].toInteger();
        if (!appendFolder(folder))
          return false;
        if (children > 0)
          pending.append({base + u'/' +
                              QString::fromLatin1(QUrl::toPercentEncoding(id)) +
                              u"/childFolders",
                          folder.displayName + u'/'});
      }
      if (page[u"@odata.nextLink"].isUndefined())
        break;
      if (!graphPage(initial, page[u"@odata.nextLink"].toString(), url))
        return false;
    }
  }
  if (result_.folders.isEmpty())
    return false;
  if (!select())
    return true;
  const auto folderId = QString::fromLatin1(
      QUrl::toPercentEncoding(result_.selectedFolder->serverIdentity));
  const auto initial = QUrl(
      base + u'/' + folderId + u"/messages?$top=" + QString::number(limit_) +
      u"&$orderby=receivedDateTime%20desc"
      "&$select=id,subject,receivedDateTime,internetMessageId,from,sender,"
      "toRecipients,ccRecipients,isRead,isDraft,flag");
  QUrl url = initial;
  if (!request_.pageToken.isEmpty() &&
      !graphPage(initial, request_.pageToken, url))
    return false;
  const auto page = fetch(url);
  if (!page[u"value"].isArray() || page[u"value"].toArray().size() > limit_)
    return false;
  if (!page[u"@odata.nextLink"].isUndefined()) {
    const auto next = page[u"@odata.nextLink"].toString();
    if (!graphPage(initial, next, url))
      return false;
    result_.nextPageToken = next;
  }
  for (const auto &item : page[u"value"].toArray()) {
    ImapEnvelopeMetadata message;
    if (!parseTime(item[u"receivedDateTime"], message) ||
        !item[u"isRead"].isBool() ||
        !recipients(item[u"toRecipients"], true, message) ||
        !recipients(item[u"ccRecipients"], true, message))
      return false;
    message.subject = line(item[u"subject"].toString());
    message.sender = address(item[u"from"], true);
    if (message.sender.isEmpty())
      message.sender = address(item[u"sender"], true);
    message.rfcMessageId = line(item[u"internetMessageId"].toString());
    if (item[u"isRead"].toBool())
      message.systemFlags |= ImapMessageSeen;
    if (item[u"isDraft"].toBool())
      message.systemFlags |= ImapMessageDraft;
    if (item[u"flag"][u"flagStatus"].toString() == u"flagged")
      message.systemFlags |= ImapMessageFlagged;
    if (!appendMessage(item[u"id"].toString(), std::move(message)))
      return false;
  }
  return true;
}

QJsonObject Operation::jmap(const QUrl &url, const QString &account,
                            const QString &method, QJsonObject arguments) {
  arguments.insert(u"accountId"_s, account);
  const QJsonObject request{
      {"using", QJsonArray{coreScope, mailScope}},
      {"methodCalls", QJsonArray{QJsonArray{method, arguments, "mail"}}}};
  const auto response =
      fetch(url, QJsonDocument(request).toJson(QJsonDocument::Compact));
  const auto results = response[u"methodResponses"].toArray();
  if (results.size() != 1)
    return {};
  const auto entry = results.at(0).toArray();
  if (entry.size() != 3 || entry.at(0).toString() != method ||
      entry.at(2).toString() != u"mail" ||
      entry.at(1)[u"accountId"].toString() != account)
    return {};
  return entry.at(1).toObject();
}

bool Operation::fastmail(const QString &account) {
  const auto session = fetch(QUrl(u"https://api.fastmail.com/jmap/session"_s));
  const auto record = session[u"accounts"][account];
  const QUrl url(session[u"apiUrl"].toString(), QUrl::StrictMode);
  if (session[u"primaryAccounts"][QString::fromLatin1(mailScope)].toString() !=
          account ||
      !record[u"isPersonal"].toBool() ||
      !record[u"accountCapabilities"][QString::fromLatin1(mailScope)]
           .isObject() ||
      !url.isValid() || url.scheme() != u"https" ||
      url.authority() != u"api.fastmail.com" || url.hasFragment() ||
      url.hasQuery() ||
      (url.path(QUrl::FullyEncoded) != u"/jmap/api/" &&
       url.path(QUrl::FullyEncoded) != u"/jmap/api"))
    return false;
  const auto inventory =
      jmap(url, account, u"Mailbox/get"_s,
           {{"ids", QJsonValue::Null},
            {"properties",
             QJsonArray{"id", "name", "role", "parentId", "totalEmails",
                        "unreadEmails", "isSubscribed", "myRights"}}});
  const auto list = inventory[u"list"].toArray();
  if (list.isEmpty() || list.size() > maxFolders ||
      !inventory[u"notFound"].toArray().isEmpty())
    return false;
  QHash<QString, QJsonObject> byId;
  for (const auto &item : list) {
    const auto id = item[u"id"].toString();
    if (!identifier(id) || byId.contains(id) ||
        line(item[u"name"].toString()).isEmpty())
      return false;
    byId.insert(id, item.toObject());
  }
  for (const auto &item : list) {
    ImapFolderMetadata folder;
    folder.serverIdentity = item[u"id"].toString();
    folder.displayName = line(item[u"name"].toString());
    auto parent = item[u"parentId"];
    QSet<QString> ancestors{folder.serverIdentity};
    while (!parent.isNull() && !parent.isUndefined()) {
      const auto id = parent.toString();
      if (!byId.contains(id) || ancestors.contains(id))
        return false;
      ancestors.insert(id);
      const auto entry = byId.value(id);
      folder.displayName =
          line(entry[u"name"].toString()) + u'/' + folder.displayName;
      if (folder.displayName.size() > 1024)
        return false;
      parent = entry[u"parentId"];
    }
    folder.specialUse = standardRole(item[u"role"].toString());
    folder.selectable = item[u"myRights"][u"mayReadItems"].toBool();
    folder.subscribed = item[u"isSubscribed"].toBool();
    if (item[u"totalEmails"].toInteger(-1) >= 0)
      folder.totalMessages = item[u"totalEmails"].toInteger();
    if (item[u"unreadEmails"].toInteger(-1) >= 0)
      folder.unreadMessages = item[u"unreadEmails"].toInteger();
    if (!appendFolder(std::move(folder)))
      return false;
  }
  if (!select())
    return true;
  const auto &folderId = result_.selectedFolder->serverIdentity;
  QJsonObject query{{"filter", QJsonObject{{"inMailbox", folderId}}},
                    {"sort", QJsonArray{QJsonObject{{"property", "receivedAt"},
                                                    {"isAscending", false}}}},
                    {"limit", limit_},
                    {"calculateTotal", true}};
  if (!request_.pageToken.isEmpty()) {
    query.insert(u"anchor"_s, request_.pageToken);
    query.insert(u"anchorOffset"_s, 1);
  }
  const auto page = jmap(url, account, u"Email/query"_s, query);
  const auto ids = page[u"ids"].toArray();
  const auto position = page[u"position"].toInteger(-1);
  const auto total = page[u"total"].toInteger(-1);
  if (!page[u"ids"].isArray() || ids.size() > limit_ || position < 0 ||
      (total >= 0 && (position > total || ids.size() > total - position)))
    return false;
  if (ids.isEmpty())
    return true;
  QSet<QString> expected;
  for (const auto &value : ids) {
    const auto id = value.toString();
    if (!identifier(id) || expected.contains(id) || id == request_.pageToken)
      return false;
    expected.insert(id);
  }
  if (total >= 0 ? total - position > ids.size() : ids.size() == limit_)
    result_.nextPageToken = ids.last().toString();

  const auto emails =
      jmap(url, account, u"Email/get"_s,
           {{"ids", ids},
            {"properties",
             QJsonArray{"id", "mailboxIds", "messageId", "receivedAt", "size",
                        "from", "sender", "to", "cc", "subject", "keywords"}}});
  if (!emails[u"list"].isArray() || !emails[u"notFound"].isArray())
    return false;
  for (const auto &id : emails[u"notFound"].toArray()) {
    if (!expected.remove(id.toString()))
      return false;
  }
  for (const auto &item : emails[u"list"].toArray()) {
    const auto id = item[u"id"].toString();
    if (!expected.remove(id) || !item[u"mailboxIds"].isObject())
      return false;
    if (!item[u"mailboxIds"][folderId].toBool())
      continue;
    ImapEnvelopeMetadata message;
    if (!parseTime(item[u"receivedAt"], message) ||
        !recipients(item[u"to"], false, message) ||
        !recipients(item[u"cc"], false, message) ||
        !item[u"keywords"].isObject())
      return false;
    message.rfcSize = item[u"size"].toInteger(0);
    message.subject = line(item[u"subject"].toString());
    message.sender = address(item[u"from"][0], false);
    if (message.sender.isEmpty())
      message.sender = address(item[u"sender"][0], false);
    message.rfcMessageId = line(item[u"messageId"][0].toString());
    const auto keywords = item[u"keywords"].toObject();
    if (keywords[u"$flagged"].toBool())
      message.systemFlags |= ImapMessageFlagged;
    if (keywords[u"$seen"].toBool())
      message.systemFlags |= ImapMessageSeen;
    if (keywords[u"$draft"].toBool())
      message.systemFlags |= ImapMessageDraft;
    if (keywords[u"$junk"].toBool())
      message.systemFlags |= ImapMessageJunk;
    if (!appendMessage(id, std::move(message)))
      return false;
  }
  return expected.isEmpty();
}

ImapSyncResult Operation::run(const QString &kind, const QString &account) {
  host_ = EmailCredentialLease::mailApiEndpoint(kind).host;
  const bool valid =
      !host_.isEmpty() && limit_ > 0 && request_.maximumMessages <= 200 &&
      (request_.inventoryOnly ||
       (!request_.role.isEmpty()
            ? standardRole(request_.role) != Role::None
            : identifier(request_.folderServerIdentity))) &&
      (request_.pageToken.isEmpty() || identifier(request_.pageToken, 3072)) &&
      EmailCredentialLease::validApiAccessToken(token_);
  bool success = false;
  if (!valid)
    failure_ = Status::Invalid;
  else if (kind == u"gmail-api")
    success = gmail();
  else if (kind == u"fastmail-jmap-mail" && identifier(account))
    success = fastmail(account);
  else if (kind == u"microsoft-graph-mail")
    success = graph();
  else
    failure_ = Status::Invalid;

  if (cancelled() || deadline_.hasExpired()) {
    success = false;
    failure_ = cancelled() ? Status::Cancelled : Status::TimedOut;
  }
  if (success && !result_.nextPageToken.isEmpty() &&
      (result_.nextPageToken == request_.pageToken ||
       !identifier(result_.nextPageToken, 3072))) {
    success = false;
    failure_ = Status::MalformedResponse;
  }
  if (!success) {
    result_ = {};
    result_.status = failure_;
  } else if (result_.status != Status::FolderUnavailable) {
    result_.status = Status::Ready;
    result_.pageComplete = result_.nextPageToken.isEmpty();
  }
  result_.diagnosticCode = imapSyncStatusCode(result_.status);
  result_.checkedUtc = QDateTime::currentDateTimeUtc();
  return std::move(result_);
}

} // namespace

ApiMailAdapter::ApiMailAdapter(Transport transport)
    : transport_(std::move(transport)) {}

ImapSyncResult ApiMailAdapter::sync(const QString &kind,
                                    const QByteArray &accessToken,
                                    const ImapPageRequest &request,
                                    GCancellable *cancel,
                                    const QString &accountId) const {
  return Operation(transport_, accessToken, request, cancel)
      .run(kind, accountId);
}

} // namespace HyprShelld::Emaild
