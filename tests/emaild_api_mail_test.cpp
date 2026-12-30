#include <gio/gio.h>

#include "email/email_client.h"
#include "api_test_adaptor.h"
#include <QSignalSpy>
#include "emaild/api_mail_adapter.h"
#include "emaild/imap_sync_coordinator.h"
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDateTime>
#include <QDBusPendingCallWatcher>
#include <QTemporaryDir>
#include <QScopeGuard>
#include <QUuid>
#include "email_identity.h"

#include <QCryptographicHash>
#include <QtEndian>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTest>
#include <QUrlQuery>

#include <type_traits>

using namespace Qt::StringLiterals;
using namespace HyprShelld::Emaild;

namespace {

using Status = ImapSyncStatus;
using Role = ImapSpecialUse;
using Reply = ApiMailAdapter::Response;

const auto gmail = u"gmail-api"_s;
const auto fastmail = u"fastmail-jmap-mail"_s;
const auto graph = u"microsoft-graph-mail"_s;
const auto token = "synthetic-test-token"_ba;
const auto account = u"personal"_s;
const auto submission = u"urn:ietf:params:jmap:submission"_s;

Reply json(const QJsonObject &object) {
  return {200, QJsonDocument(object).toJson(QJsonDocument::Compact)};
}

QJsonObject dataPart(const QByteArray &bytes) {
  return {{"size", bytes.size()},
          {"data", QString::fromLatin1(
                       bytes.toBase64(QByteArray::Base64UrlEncoding |
                                      QByteArray::OmitTrailingEquals))}};
}

ImapPageRequest bodyRequest(const ImapSyncResult &headers) {
  ImapPageRequest request;
  if (headers.selectedFolder && !headers.messages.isEmpty()) {
    request.folderServerIdentity = headers.selectedFolder->serverIdentity;
    request.expectedUidValidity = headers.selectedFolder->uidValidity;
    const auto &first = headers.messages.first();
    request.body =
        BodyRequest{first.uid, first.rfcSize, first.nativeId, {}, {}};
  }
  return request;
}

struct Fixture {
  QList<QUrl> urls;
  QList<QJsonArray> methods;
  bool validRequests = true;
  bool unsafeRoute = false;
  bool wrongAccount = false;
  bool loop = false;
  QString parentName = u"Aliases"_s;
  bool noteMembership = false;
  bool missing = false;
  bool nested = false;
  bool bodyProjection = false;
  bool unlabeled = false;
  bool inJunk = false;
  QJsonValue thread = u"Topic_9-a"_s;
  QJsonValue listedThread = QJsonValue::Undefined;
  bool malformedRecipient = false;
  bool excessive = false;
  QJsonArray visibleRecipients(bool exchange, const QJsonObject &recipient) const {
    QJsonArray rows{recipient};
    if (malformedRecipient)
      for (auto invalid : {"/O=TEST/CN=1", "undisclosed-recipients:", "person@", "a b@example.test"})
        rows.append(exchange
            ? QJsonObject{{"emailAddress", QJsonObject{{"address", invalid}}}}
            : QJsonObject{{"email", invalid}});
    if (excessive)
      for (int i = 0; i < 300; ++i) {
        const auto email = QStringLiteral("user%1@example.test").arg(i);
        rows.append(exchange
            ? QJsonObject{{"emailAddress", QJsonObject{{"address", email}}}}
            : QJsonObject{{"email", email}});
      }
    return rows;
  }

  QString gmailReply =
      "=?UTF-8?Q?Smith=2C_Jo?= <jo@example.test>, help@example.test";
  QString gmailReferences = "<parent@example.test>";
  QJsonArray jmapReply{QJsonObject{{"name", "A, \"Jo\" <a@example.test>"},
                                   {"email", "jo@example.test"}}};
  std::optional<QJsonObject> readMessage;
  QJsonObject inlinePart;
  std::optional<QJsonObject> graphPlain;
  bool selectingFile = false;
  QJsonObject graphFiles;
  Reply raw;
  QString downloadUrl;
  std::optional<QJsonObject> blob;
  QJsonArray identities;
  int identityLookups = 0;
  int identityStatus = 200;
  bool wrongIdentityAccount = false;
  bool submissionAvailable = true;
  bool readOnly = false;
  QString primarySubmission = account;
  GCancellable *cancelIdentity = nullptr;

  ApiMailAdapter adapter(const QString &host) {
    return ApiMailAdapter([this, host](const QNetworkRequest &request,
                                       const QByteArray &body) {
      const auto url = request.url();
      urls.append(url);
      if (url.scheme() != u"https" || url.authority() != host ||
          request.rawHeader("Authorization") != "Bearer " + token ||
          request.attribute(QNetworkRequest::RedirectPolicyAttribute) !=
              QNetworkRequest::ManualRedirectPolicy ||
          request.attribute(QNetworkRequest::CookieLoadControlAttribute) !=
              QNetworkRequest::Manual ||
          request.attribute(QNetworkRequest::CookieSaveControlAttribute) !=
              QNetworkRequest::Manual ||
          request.attribute(QNetworkRequest::AuthenticationReuseAttribute) !=
              QNetworkRequest::Manual ||
          (host != u"api.fastmail.com" && !body.isEmpty()) ||
          body.contains(token) || url.toEncoded().contains(token)) {
        validRequests = false;
        return Reply{403, {}};
      }
      if (readMessage && host == u"gmail.googleapis.com") {
        const QUrlQuery query(url);
        if (url.path() ==
                u"/gmail/v1/users/me/messages/abc/attachments/inline" &&
            query.queryItemValue("fields") == "size,data")
          return json(inlinePart);
        if (url.path() != u"/gmail/v1/users/me/messages/abc" ||
            query.queryItemValue("format") != "full" ||
            query.queryItemValue("fields").contains("raw"))
          validRequests = false;
        return json(*readMessage);
      }
      if (readMessage && host == u"graph.microsoft.com") {
        const auto prefer = request.rawHeader("Prefer");
        if (!prefer.contains("IdType=\"ImmutableId\""))
          validRequests = false;
        if (url.path() == u"/v1.0/me/messages/one/attachments") {
          if (QUrlQuery(url).queryItemValue("$select") !=
                  "id,name,size,contentType,isInline" ||
              url.query().contains("contentBytes"))
            validRequests = false;
          return json(graphFiles);
        }
        if (url.path() == u"/v1.0/me/messages/one/attachments/file=/$value") {
          if (!selectingFile ||
              request.rawHeader("Accept") != "application/octet-stream")
            validRequests = false;
          return raw;
        }
        const bool text = prefer.contains("outlook.body-content-type=\"text\"");
        if (url.path() != u"/v1.0/me/messages/one" ||
            QUrlQuery(url).queryItemValue("$select") !=
                (selectingFile ? "id,parentFolderId,hasAttachments"
                               : "id,parentFolderId,hasAttachments,body") ||
            (selectingFile
                 ? prefer.contains("body-content-type")
                 : (text ? !graphPlain
                         : !prefer.contains(
                               "outlook.body-content-type=\"html\""))))
          validRequests = false;
        return json(text && graphPlain ? *graphPlain : *readMessage);
      }
      if (host == u"gmail.googleapis.com")
        return google(url);
      if (host == u"graph.microsoft.com")
        return microsoft(url);
      return jmap(url, body);
    });
  }

  Reply google(const QUrl &url) {
    const auto path = url.path();
    if (path == u"/gmail/v1/users/me/settings/sendAs") {
      ++identityLookups;
      if (QUrlQuery(url).queryItems().size() != 1 ||
          QUrlQuery(url).queryItemValue("fields") !=
              "sendAs(sendAsEmail,displayName,isPrimary,isDefault,"
              "verificationStatus)")
        validRequests = false;
      if (cancelIdentity)
        g_cancellable_cancel(cancelIdentity);
      if (identityStatus != 200)
        return {identityStatus, "private provider error"};
      return json({{"sendAs", identities}});
    }
    if (path == u"/gmail/v1/users/me/labels")
      return json(
          {{"labels",
            QJsonArray{QJsonObject{{"id", "INBOX"}, {"name", "Inbox"}},
                       QJsonObject{{"id", "SENT"}, {"name", "Sent"}},
                       QJsonObject{{"id", inJunk ? "SPAM" : "TRASH"},
                                   {"name", inJunk ? "Localized" : "Trash"}},
                       QJsonObject{{"id", "Label_7"},
                                   {"name", "Aliases/work@example.test"}}}}});
    if (path == u"/gmail/v1/users/me/messages") {
      const auto next = QUrlQuery(url).queryItemValue("pageToken");
      if (next.isEmpty() || loop)
        return json({{"messages", QJsonArray{QJsonObject{{"id", "abc"}, {"threadId", listedThread}}}},
                     {"nextPageToken", "abc+/="}});
      return json({{"resultSizeEstimate", 0}});
    }
    if (path == u"/gmail/v1/users/me/messages/abc") {
      const QUrlQuery query(url);
      if (query.queryItemValue("format") != "metadata" ||
          query.queryItemValue("fields").contains("body") ||
          !query.queryItemValue("fields").split(u',').contains("threadId") ||
          query.allQueryItemValues("metadataHeaders") !=
              QStringList({"From", "To", "Cc", "Subject", "Message-ID", "Date",
                           "Reply-To", "References", "In-Reply-To"}))
        validRequests = false;
      const QJsonArray headers{
          QJsonObject{{"name", "Subject"},
                      {"value", "=?UTF-8?Q?Email_=E2=9C=93?="}},
          QJsonObject{{"name", "FROM"}, {"value", "Team <news@example.test>"}},
          QJsonObject{{"name", "To"}, {"value", excessive
              ? QStringLiteral("destination_with_a_long_label@example.test, ").repeated(300)
              : QStringLiteral("work@example.test")}},
          QJsonObject{{"name", "Cc"}, {"value", "friend@example.test"}},
          QJsonObject{{"name", "REPLY-To"}, {"value", gmailReply}},
          QJsonObject{{"name", "References"}, {"value", gmailReferences}},
          QJsonObject{{"name", "In-Reply-To"},
                      {"value", "<first@example.test>"}},
          QJsonObject{{"name", "Bcc"}, {"value", "private@example.test"}},
          QJsonObject{{"name", "Message-ID"}, {"value", "<id@example.test>"}}};
      return json({{"id", wrongAccount ? "def" : "abc"},
                   {"threadId", thread},
                   {"labelIds", unlabeled ? QJsonValue::Undefined :
                       QJsonValue(QJsonArray{"INBOX", "Label_7", "STARRED", "UNREAD",
                                            inJunk ? "SPAM" : "TRASH"})},
                   {"sizeEstimate", 456},
                   {"internalDate", "1700000000000"},
                   {"payload", QJsonObject{{"headers", headers}}}});
    }
    validRequests = false;
    return {404, {}};
  }

  Reply jmap(const QUrl &url, const QByteArray &body) {
    if (url.path() == u"/jmap/session" && body.isEmpty()) {
      const auto scope = u"urn:ietf:params:jmap:mail"_s;
      QJsonObject capabilities{{scope, QJsonObject{}}};
      if (submissionAvailable)
        capabilities[submission] = QJsonObject{};
      if (blob)
        capabilities["urn:ietf:params:jmap:blob"] = QJsonObject{};
      return json(
          {{"accounts",
            QJsonObject{
                {account, QJsonObject{{"isPersonal", true},
                                      {"isReadOnly", readOnly},
                                      {"accountCapabilities", capabilities}}}}},
           {"username", "me@example.test"},
           {"capabilities", capabilities},
           {"downloadUrl", downloadUrl},
           {"primaryAccounts",
            QJsonObject{{scope, wrongAccount ? "other" : "personal"},
                        {submission, primarySubmission}}},
           {"apiUrl", unsafeRoute ? "https://unrelated.example.test/jmap/api/"
                                  : "https://api.fastmail.com/jmap/api/"}});
    }
    if (url.path() == u"/jmap/download/personal/GTEST/attachment" &&
        body.isEmpty()) {
      if (!selectingFile)
        validRequests = false;
      return raw;
    }
    if (url.path() != u"/jmap/api/" || body.isEmpty())
      validRequests = false;
    const auto request = QJsonDocument::fromJson(body).object();
    const auto call = request[u"methodCalls"][0].toArray();
    methods.append(call);
    if (call.size() != 3 || call.at(1)[u"accountId"] != account ||
        (!readMessage && body.contains("body")) || body.contains("bcc") ||
        (!readMessage && body.contains("attachments")) ||
        request[u"methodCalls"].toArray().size() != 1)
      validRequests = false;
    const auto method = call.at(0).toString();
    QJsonObject result{{"accountId", account}};
    if (method == u"Identity/get") {
      ++identityLookups;
      if (!request[u"using"].toArray().contains(submission) ||
          !call.at(1)[u"ids"].isNull() ||
          call.at(1)[u"properties"].toArray() !=
              QJsonArray{"id", "email", "name"})
        validRequests = false;
      if (identityStatus != 200)
        return {identityStatus, "private provider error"};
      if (wrongIdentityAccount)
        result["accountId"] = "other";
      result["list"] = identities;
      result["notFound"] = QJsonArray{};
    } else if (method == u"Blob/get" && blob) {
      if (!selectingFile ||
          call.at(1)[u"ids"].toArray() != QJsonArray{"GTEST"} ||
          !request[u"using"].toArray().contains("urn:ietf:params:jmap:blob") ||
          !call.at(1)[u"properties"].toArray().contains("data:asBase64"))
        validRequests = false;
      result["list"] = QJsonArray{*blob};
      result["notFound"] = QJsonArray{};
    } else if (readMessage && method != u"Mailbox/get") {
      if (method != u"Email/get" ||
          call.at(1)[u"ids"].toArray() != QJsonArray{"mail1"} ||
          !call.at(1)[u"bodyProperties"].toArray().contains("blobId") ||
          !call.at(1)[u"properties"].toArray().contains("attachments") ||
          body.contains("fetchAllBodyValues") ||
          (selectingFile
               ? body.contains("BodyValues") || body.contains("bodyValues")
               : !call.at(1)[u"fetchTextBodyValues"].toBool() ||
                     call.at(1)[u"maxBodyValueBytes"].toInteger() !=
                         maximumPlainBodyBytes ||
                     !call.at(1)[u"fetchHTMLBodyValues"].toBool() ||
                     !call.at(1)[u"properties"].toArray().contains("htmlBody")))
        validRequests = false;
      result["list"] = QJsonArray{*readMessage};
      result["notFound"] = QJsonArray{};
    } else if (method == u"Mailbox/get") {
      const QJsonObject read{{"mayReadItems", true}};
      QJsonArray boxes{
          QJsonObject{{"id", "primary"},
                      {"name", "Inbox"},
                      {"role", "inbox"},
                      {"myRights", read}},
          QJsonObject{
              {"id", "parent"},
              {"name", parentName},
              {"role", QJsonValue::Null},
              {"myRights", QJsonObject{{"mayReadItems", false}}},
              {"parentId", loop ? "parent" : QJsonValue(QJsonValue::Null)}},
          QJsonObject{{"id", "sent-folder"},
                      {"name", "Outgoing"},
                      {"role", "sent"},
                      {"myRights", read}},
          QJsonObject{{"id", inJunk ? "junk-folder" : "trash-folder"},
                      {"name", inJunk ? "Localized" : "Deleted"},
                      {"role", inJunk ? "junk" : "trash"},
                      {"myRights", read}}};
      if (!missing)
        boxes.append(QJsonObject{{"id", "alias"},
                                 {"name", "work@example.test"},
                                 {"parentId", "parent"},
                                 {"isSubscribed", false},
                                 {"myRights", read},
                                 {"totalEmails", 2},
                                 {"unreadEmails", 1}});
      if (noteMembership)
        boxes.append(QJsonObject{{"id", "n"}, {"name", "Notes"}, {"myRights", read}});
      result["list"] = boxes;
      result["notFound"] = QJsonArray{};
    } else if (method == u"Email/query") {
      const bool older = call.at(1)[u"anchor"] == "mail1";
      result["ids"] = QJsonArray{older ? "mail2" : "mail1"};
      result["position"] = older ? 1 : 0;
      result["total"] = 2;
    } else if (method == u"Email/get") {
      const auto properties = call.at(1)[u"properties"].toArray();
      if (!properties.contains("replyTo") || !properties.contains("threadId") ||
          !properties.contains("references") ||
          !properties.contains("inReplyTo") || properties.contains("bcc") ||
          properties.contains("headers"))
        validRequests = false;
      result["list"] = QJsonArray{QJsonObject{
          {"id", call.at(1)[u"ids"][0]},
          {"threadId", thread},
          {"mailboxIds", QJsonObject{{"alias", true}, {inJunk ? "junk-folder" : "primary", true}}},
          {"subject", "A message"},
          {"messageId", QJsonArray{"id@example.test"}},
          {"replyTo", jmapReply},
          {"references",
           QJsonArray{"first@example.test", "parent@example.test"}},
          {"inReplyTo", QJsonArray{"parent@example.test"}},
          {"receivedAt", "2026-12-05T08:00:01Z"},
          {"size", 420},
          {"keywords", QJsonObject{{"$flagged", true}, {"$seen", true}}},
          {"from", QJsonArray{QJsonObject{{"email", "person@example.test"},
                                          {"name", "Person"}}}},
          {"to", visibleRecipients(false, QJsonObject{{"email", "work@example.test"}})},
          {"cc", QJsonArray{QJsonObject{{"email", "friend@example.test"}}}},
          {"bcc", QJsonArray{QJsonObject{{"email", "private@example.test"}}}}}};
      if (noteMembership) {
        auto item = result.value("list").toArray().first().toObject();
        item["mailboxIds"] = QJsonObject{{"alias", true}, {"n", true}};
        result["list"] = QJsonArray{item};
      }
      if (call.at(1)[u"ids"].toArray().contains("older")) {
        auto list = result.value("list").toArray();
        auto older = list.first().toObject();
        older["id"] = "older";
        older["mailboxIds"] = QJsonObject{{"sent-folder", true}};
        list.append(older);
        result["list"] = list;
      }
      result["notFound"] = QJsonArray{};
    } else {
      validRequests = false;
      return {400, {}};
    }
    return json({{"methodResponses",
                  QJsonArray{QJsonArray{method, result, call.at(2)}}}});
  }

  Reply microsoft(const QUrl &url) {
    const auto path = url.path();
    const QUrlQuery query(url);
    if (path == u"/v1.0/me") {
      ++identityLookups;
      validRequests &= query.queryItemValue("$select") == "id,mail,displayName";
      return json({{"id", "graph-user"}, {"displayName", "Studio"},
                   {"mail", "work@example.test"}});
    }
    if (path.endsWith("/archive"))
      return {404, {}};
    if (query.queryItemValue("$select") == "id")
      return json({{"id", path.section('/', -1) + "-id"}});
    if (path == u"/v1.0/me/mailFolders")
      return json(
          {{"value", QJsonArray{QJsonObject{{"id", "inbox-id"},
                                            {"displayName", "Posteingang"},
                                            {"childFolderCount", 1}},
                                QJsonObject{{"id", "sentitems-id"},
                                            {"displayName", "Gesendet"},
                                            {"childFolderCount", 0}},
                                QJsonObject{{"id", inJunk ? "junkemail-id" : "deleteditems-id"},
                                            {"displayName", "Gelöscht"},
                                            {"childFolderCount", 0}}}}});
    if (path == u"/v1.0/me/mailFolders/inbox-id/childFolders") {
      nested = true;
      return json(
          {{"value", QJsonArray{QJsonObject{{"id", "child-id"},
                                            {"displayName", "Alias"},
                                            {"childFolderCount", 0}}}}});
    }
    if (!path.endsWith("/messages") || !query.hasQueryItem("$select") ||
        query.queryItemValue("$select").contains("body") ||
        query.queryItemValue("$select").contains("bcc", Qt::CaseInsensitive) ||
        query.queryItemValue("$select").contains("internetMessageHeaders") ||
        (!query.hasQueryItem("$skip") && !query.queryItemValue("$select").split(u',').contains("conversationId")) ||
        !query.queryItemValue("$select").split(u',').contains("replyTo"))
      validRequests = false;
    if (query.hasQueryItem("$skip"))
      return json({{"value", QJsonArray{}}});
    auto next =
        QUrl::fromEncoded(url.toEncoded().replace("%20", "+") + "&$skip=1");
    if (unsafeRoute)
      next.setHost("unrelated.example.test");
    if (bodyProjection)
      next.setQuery("$select=id,body&$skip=1");
    const QJsonObject recipient{
        {"emailAddress", QJsonObject{{"address", "alias@example.test"}}}};
    return json(
        {{"value",
          QJsonArray{QJsonObject{
              {"id", "one"},
              {"subject", "Graph"},
              {"isRead", true},
              {"receivedDateTime", "2026-12-05T08:00:01Z"},
              {"from", recipient},
              {"internetMessageId", "<graph@example.test>"},
              {"conversationId", thread},
              {"toRecipients", visibleRecipients(true, recipient)},
              {"ccRecipients", QJsonArray{recipient}},
              {"replyTo", QJsonArray{QJsonObject{
                              {"emailAddress",
                               QJsonObject{{"name", "Doe, Jo"},
                                           {"address", "jo@example.test"}}}}}},
              {"bccRecipients",
               QJsonArray{QJsonObject{
                   {"emailAddress",
                    QJsonObject{{"address", "private@example.test"}}}}}},
              {"flag", QJsonObject{{"flagStatus", "flagged"}}}}}},
         {"@odata.nextLink", next.toString(QUrl::FullyEncoded)}});
  }
};

struct GmailFixture {
  Fixture profile;
  LocalDraft draft;
  OutboundMessage message;
  QString identityId;
  Reply response = json({{"id", "remote"}, {"labelIds", QJsonArray{"SENT"}}});
  QString fault;
  QStringList calls;
  QJsonObject posted;
  int submissionTimeoutMs = 0;
  int pageSize = 0;

  explicit GmailFixture(QString subject = u"Re: Workshop"_s,
                        QString parent = u"<parent+id@example.test>"_s) {
    profile.identities = {
        QJsonObject{{"sendAsEmail", "me@example.test"}, {"isPrimary", true}},
        QJsonObject{{"sendAsEmail", "work@example.test"},
                    {"verificationStatus", "accepted"}}};
    draft.to = "to@example.test";
    draft.bcc = "hidden@example.test";
    draft.subject = subject;
    draft.plainBody = "Hello";
    draft.inReplyTo = parent;
    draft.references = parent;
    draft.identityAddress = "work@example.test";
    message = prepareMessage(draft,
                             QUuid::createUuid().toString(QUuid::WithoutBraces),
                             1700000000000)
                  .value();
    identityId = HyprShelld::EmailIdentity::make(u"gmail", message.sender)->id;
  }

  Reply respond(const QNetworkRequest &request, const QByteArray &body) {
    auto &valid = profile.validRequests;
    const auto url = request.url();
    const auto path = url.path();
    const QUrlQuery query(url);
    valid &= url.scheme() == u"https" &&
             url.authority() == u"gmail.googleapis.com" && !url.hasFragment() &&
             path.startsWith(u"/gmail/v1/users/me/") &&
             request.attribute(QNetworkRequest::RedirectPolicyAttribute) ==
                 QNetworkRequest::ManualRedirectPolicy &&
             request.rawHeader("Authorization") == "Bearer " + token &&
             !url.toEncoded().contains(token) &&
             !url.toEncoded().contains("hidden") &&
             !url.toEncoded().contains("Bcc");
    if (path.endsWith(u"/messages/send")) {
      calls.append("send");
      submissionTimeoutMs = request.transferTimeout();
      valid &=
          !url.hasQuery() && !body.isEmpty() &&
          request.rawHeader("Content-Type") == "application/json" &&
          request.header(QNetworkRequest::ContentLengthHeader).toLongLong() ==
              body.size() &&
          request.attribute(QNetworkRequest::DoNotBufferUploadDataAttribute)
              .toBool();
      posted = QJsonDocument::fromJson(body).object();
      const auto mime = QByteArray::fromBase64(posted["raw"].toString().toLatin1(),
                                               QByteArray::Base64UrlEncoding);
      message.messageId = QString::fromLatin1(mime.split('\n').value(1).mid(12).trimmed());
      valid &= message.messageId.startsWith(u'<') && message.messageId.endsWith(u"@example.test>");
      return response;
    }
    valid &= body.isEmpty();
    if (path.endsWith(u"/messages") && query.hasQueryItem("q")) {
      const bool sent = query.hasQueryItem("labelIds");
      calls.append(sent ? "findSent" : "findParent");
      valid &=
          query.queryItemValue("maxResults") == "2" &&
          (!sent || query.queryItemValue("labelIds") == "SENT") &&
          query.queryItemValue("q", QUrl::FullyDecoded) ==
              u"rfc822msgid:" + (sent ? message.messageId : draft.inReplyTo);
      if (fault == "offline")
        return {503, {}};
      if (fault == "absent")
        return json({{"resultSizeEstimate", 0}});
      const QJsonObject row{{"id", sent ? "remote" : "parent"},
                            {"threadId", "discussion"}};
      if (fault == "several")
        return json({{"messages", QJsonArray{row, row}}});
      if (fault == "more")
        return json({{"messages", QJsonArray{row}}, {"nextPageToken", "more"}});
      return json({{"messages", QJsonArray{row}}});
    }
    if (path.endsWith(u"/messages/parent") ||
        path.endsWith(u"/messages/remote")) {
      const bool sent = path.endsWith(u"/remote");
      calls.append(sent ? "sent" : "parent");
      const auto fields = query.allQueryItemValues("metadataHeaders");
      valid &= query.queryItemValue("format") == "metadata" &&
               !query.queryItemValue("fields").contains("body") &&
               (fields.size() > 2 ||
                fields == QStringList{"Message-ID", sent ? "From" : "Subject"});
      const auto id = sent ? message.messageId : draft.inReplyTo;
      QJsonArray headers{
          QJsonObject{
              {"name", "Message-ID"},
              {"value", fault == "mismatch" ? u"<else@example.test>"_s : id}},
          QJsonObject{{"name", "Subject"},
                      {"value", "=?UTF-8?Q?RE=3A_Workshop?="}},
          QJsonObject{{"name", "From"},
                      {"value", fault == "sender"
                                    ? "other@example.test"
                                    : "Studio <work@example.test>"}},
          QJsonObject{{"name", "To"}, {"value", draft.to}},
          QJsonObject{{"name", "Bcc"}, {"value", draft.bcc}}};
      if (fault == "duplicate")
        headers.append(headers.first());
      QJsonArray labels{sent && fault != "wrongFolder" ? "SENT" : "INBOX"};
      if (fault == "draft")
        labels.append("DRAFT");
      return json({{"id", sent ? "remote" : "parent"},
                   {"threadId", fault == "thread" ? "other" : "discussion"},
                   {"labelIds", labels},
                   {"sizeEstimate", 456},
                   {"internalDate", "1700000000000"},
                   {"payload", QJsonObject{{"headers", headers}}}});
    }
    if (path.endsWith(u"/messages"))
      pageSize = query.queryItemValue("maxResults").toInt();
    calls.append(url.fileName());
    return profile.google(url);
  }

  ApiMailAdapter adapter() {
    return ApiMailAdapter([this](const auto &request, const auto &body) {
      return respond(request, body);
    });
  }

  GmailResult submit() {
    return adapter().submitGmail(token, message, identityId, [this] {
      calls.append("checkpoint");
      return fault != "checkpoint";
    });
  }

  GmailResult check(const QString &id = {}) {
    return adapter().checkGmail(token, id, message.messageId, message.sender);
  }
};

struct GraphFixture {
  Fixture profile;
  LocalDraft draft{.to = u"to@example.test"_s,
                   .bcc = u"hidden@example.test"_s,
                   .subject = u"Re: Workshop"_s,
                   .plainBody = u"Hello"_s,
                   .inReplyTo = u"<parent+id@example.test>"_s,
                   .references = u"<parent+id@example.test>"_s,
                   .identityAddress = u"work@example.test"_s};
  Reply response{202, {}};
  QString fault;
  QStringList calls;

  Reply respond(const QNetworkRequest &request, const QByteArray &body) {
    auto &valid = profile.validRequests;
    const auto url = request.url();
    const auto path = url.path();
    const QUrlQuery query(url);
    valid &= url.scheme() == u"https" && url.authority() == u"graph.microsoft.com" &&
             !url.hasFragment() && !url.toEncoded().contains(token) &&
             !url.toEncoded().contains("hidden") &&
             request.attribute(QNetworkRequest::RedirectPolicyAttribute) ==
                 QNetworkRequest::ManualRedirectPolicy &&
             request.rawHeader("Authorization") == "Bearer " + token &&
             request.rawHeader("Prefer").contains("IdType=\"ImmutableId\"");
    if (path == u"/v1.0/me/messages/parent/createReply") {
      calls.append("reply");
      const auto mime = QByteArray::fromBase64(body);
      valid &= body == mime.toBase64() &&
               request.rawHeader("Content-Type").startsWith("text/plain") &&
               request.attribute(QNetworkRequest::DoNotBufferUploadDataAttribute).toBool() &&
               mime.contains("\r\nFrom: work@example.test\r\n") &&
               mime.contains("\r\nIn-Reply-To: <parent+id@example.test>\r\n") &&
               mime.contains("\r\nReferences: <parent+id@example.test>\r\n") &&
               mime.contains("\r\nBcc: hidden@example.test\r\n") &&
               mime.contains("Content-Disposition: attachment") &&
               mime.contains("\r\ndGVzdA==\r\n");
      auto result = json({{"id", "immutable=="}, {"isDraft", true},
                          {"conversationId", "topic"}, {"changeKey", "v1"}});
      result.status = 201;
      return result;
    }
    valid &= body.isEmpty();
    if (path == u"/v1.0/me") {
      calls.append("me");
      if (fault == "revoked")
        return json({{"id", "graph-user"}, {"mail", "other@example.test"}});
      return profile.microsoft(url);
    }
    if (path == u"/v1.0/me/messages") {
      calls.append("parent");
      valid &= query.queryItemValue("$filter", QUrl::FullyDecoded) ==
               u"internetMessageId eq '<parent+id@example.test>'";
      return json({{"value", QJsonArray{QJsonObject{
          {"id", "parent"}, {"internetMessageId", draft.inReplyTo},
          {"conversationId", "topic"}, {"subject", "Workshop"}, {"isDraft", false}}}}});
    }
    if (path == u"/v1.0/me/messages/immutable==/send") {
      valid &= calls.contains("draft") && !url.hasQuery() &&
               request.rawHeader("If-Match") == "W/\"v1\"" &&
               request.attribute(QNetworkRequest::DoNotBufferUploadDataAttribute).toBool() &&
               request.rawHeader("Content-Length") == "0";
      calls.append("send");
      return response;
    }
    if (path == u"/v1.0/me/messages/immutable==") {
      const bool sent = calls.contains("send");
      calls.append(sent ? "sent" : "draft");
      if (sent && fault == "absent")
        return {404, {}};
      // A server may return blind addresses even if the projection omits them.
      const auto fields = query.queryItemValue("$select");
      valid &= fields.contains("bccRecipients") == !sent;
      const auto recipient = [](const QString &address) {
        return QJsonObject{{"emailAddress", QJsonObject{{"address", address}}}};
      };
      const auto from = recipient(sent && fault == "sender" ? u"other@example.test"_s
                                                            : draft.identityAddress);
      return json({{"id", "immutable=="}, {"isDraft", !sent},
                   {"conversationId", "topic"}, {"changeKey", "v1"}, {"@odata.etag", "W/\"v1\""},
                   {"subject", draft.subject}, {"isRead", true}, {"hasAttachments", true},
                   {"from", from}, {"sender", from}, {"replyTo", QJsonArray{}},
                   {"toRecipients", QJsonArray{recipient(draft.to)}}, {"ccRecipients", QJsonArray{}},
                   {"bccRecipients", QJsonArray{recipient(draft.bcc)}},
                   {"internetMessageId", "<rewritten@example.test>"},
                   {"parentFolderId", sent && fault != "wrongFolder" ? "sentitems-id" : "drafts-id"},
                   {"sentDateTime", "2026-12-05T08:00:01Z"},
                   {"receivedDateTime", "2026-12-05T08:00:01Z"}});
    }
    if (path == u"/v1.0/me/mailFolders/sentitems-id/messages") {
      valid &= !query.queryItemValue("$select").contains("bccRecipients");
      return json({{"value", QJsonArray{}}});
    }
    return profile.microsoft(url);
  }

  ApiMailAdapter adapter() {
    return ApiMailAdapter([this](const auto &request, const auto &body) {
      return respond(request, body);
    });
  }
};

struct FastmailFixture {
  OutboundMessage message{
      u"work@example.test"_s,
      {u"to@example.test"_s, u"hidden@example.test"_s},
      "Message-ID: <queued@example.test>\r\n"
      "From: work@example.test\r\nTo: to@example.test\r\n\r\nHello\r\n"_ba,
      u"<queued@example.test>"_s};
  const QString identityId =
      HyprShelld::EmailIdentity::make(u"alias", message.sender)->id;
  const QString emailId = u"remote"_s;
  const QString drafts = u"folder1"_s;
  const QString sent = u"folder2"_s;
  const QJsonObject patch{{"mailboxIds/folder1", QJsonValue::Null},
                          {"mailboxIds/folder2", true},
                          {"keywords/$draft", QJsonValue::Null}};
  QString fault;
  bool valid = true;
  bool filed = false;
  bool duplicate = false;
  bool engine = false;
  QStringList calls;
  Reply respond(const QNetworkRequest &request, const QByteArray &body) {
    const auto url = request.url();
    valid &= url.scheme() == u"https" &&
             url.authority() == u"api.fastmail.com" && !url.hasFragment() &&
             !url.hasQuery() &&
             request.attribute(QNetworkRequest::RedirectPolicyAttribute) ==
                 QNetworkRequest::ManualRedirectPolicy &&
             request.rawHeader("Authorization") == "Bearer " + token &&
             !body.contains(token);
    if (url.path() == u"/jmap/session") {
      calls.append("session");
      valid &= body.isEmpty();
      Fixture fixture;
      fixture.readOnly = fault == u"readonly";
      fixture.unsafeRoute = fault == u"api";
      if (fault == u"account")
        fixture.primarySubmission = "other";
      auto session =
          QJsonDocument::fromJson(fixture.jmap(url, body).body).object();
      session["uploadUrl"] =
          fault == u"origin"
              ? "https://example.test/jmap/upload/{accountId}/"
              : "https://api.fastmail.com/jmap/upload/{accountId}/";
      return json(session);
    }
    if (url.path() == u"/jmap/upload/personal/") {
      calls.append("upload");
      if (engine) {
        message.mime = body;
        message.messageId = QString::fromLatin1(body.split('\n').value(1).mid(12).trimmed());
        valid &= message.messageId.startsWith(u'<') &&
                 message.messageId.endsWith(u"@example.test>") &&
                 body.contains("proof.txt") && !body.contains("Bcc:");
      }
      valid &= request.rawHeader("Content-Type") == "message/rfc822" &&
               body == message.mime && !body.contains("hidden@example.test");
      if (fault == u"redirect")
        return {307, {}};
      return json({{"accountId", account},
                   {"type", "message/rfc822"},
                   {"blobId", "blob"},
                   {"size", fault == u"size" ? 0 : body.size()}});
    }
    const auto doc = QJsonDocument::fromJson(body).object();
    const auto method = doc[u"methodCalls"][0][0].toString();
    const auto args = doc[u"methodCalls"][0][1];
    const auto tag = doc[u"methodCalls"][0][2].toString();
    calls.append(method);
    valid &= url.path() == u"/jmap/api/" &&
             doc[u"methodCalls"].toArray().size() == 1 &&
             request.rawHeader("Content-Type") == "application/json" &&
             args[u"accountId"] == account && !tag.isEmpty() &&
             (!body.contains("hidden@example.test") ||
              method == u"EmailSubmission/set");
    if (method == u"EmailSubmission/set" || method == u"Email/set" || method == u"Email/import")
      valid &= request.attribute(QNetworkRequest::DoNotBufferUploadDataAttribute).toBool() &&
               request.header(QNetworkRequest::ContentLengthHeader).toLongLong() == body.size();
    if (method.startsWith(u"EmailSubmission/") || method == u"Identity/get")
      valid &= doc[u"using"].toArray().contains(submission);

    QJsonObject result{{"accountId", account}};
    QJsonArray extra;
    if (method == u"Mailbox/get") {
      const QJsonObject rights{{"mayReadItems", true},
                               {"mayAddItems", true},
                               {"mayRemoveItems", fault != u"denied"}};
      result["list"] = QJsonArray{
          QJsonObject{{"id", drafts}, {"name", "Drafts"}, {"role", "drafts"}, {"myRights", rights}},
          QJsonObject{{"id", sent}, {"name", "Sent"}, {"role", "sent"}, {"myRights", rights}}};
      result["notFound"] = QJsonArray{};
    } else if (method == u"Identity/get") {
      result["list"] = QJsonArray{
          QJsonObject{{"id", "other"}, {"email", "default@example.test"}},
          QJsonObject{{"id", fault == u"replaced" ? "replacement" : "alias"},
                      {"email", fault == u"reassigned" ? "new@example.test"
                                                       : "work@example.test"},
                      {"isEnabled", fault != u"disabled"}}};
      result["notFound"] = QJsonArray{};
    } else if (method == u"Email/import") {
      const auto draft = args[u"emails"][u"draft"];
      valid &= draft[u"blobId"] == u"blob"_s &&
               draft[u"keywords"][u"$draft"].toBool() &&
               draft[u"mailboxIds"].toObject() == QJsonObject{{drafts, true}};
      if (duplicate)
        result["notCreated"] =
            QJsonObject{{"draft", QJsonObject{{"type", "alreadyExists"},
                                              {"existingId", emailId}}}};
      else
        result["created"] = QJsonObject{
            {"draft",
             QJsonObject{{"id", emailId},
                         {"size", message.mime.size()},
                         {"blobId", fault == u"changed" ? "other" : "blob"}}}};
    } else if (method == u"EmailSubmission/set") {
      const auto submission = args[u"create"][u"send"];
      const auto envelope = submission[u"envelope"];
      valid &= calls.size() >= 2 &&
               (engine || calls.at(calls.size() - 2) == u"checkpoint") &&
               submission[u"identityId"] == u"alias"_s &&
               submission[u"emailId"] == emailId &&
               envelope[u"mailFrom"][u"email"] == message.sender &&
               envelope[u"rcptTo"] ==
                   QJsonArray{QJsonObject{{"email", "to@example.test"}},
                              QJsonObject{{"email", "hidden@example.test"}}} &&
               args[u"onSuccessUpdateEmail"][u"#send"].toObject() == patch;
      if (fault == u"interrupted")
        return {};
      if (fault.startsWith(u"method-")) {
        const auto type = fault.mid(7);
        const bool wrong = type == u"uncorrelated";
        const QJsonObject error{{"type", wrong ? u"serverFail"_s : type}};
        QJsonArray responses{
            QJsonArray{"error", error, wrong ? u"other"_s : tag}};
        if (type == u"serverFail")
          responses.append(QJsonArray{method, result, tag});
        return json({{"methodResponses", responses}});
      }
      if (fault == u"rateLimit" || fault == u"invalidRecipients")
        result["notCreated"] =
            QJsonObject{{"send", QJsonObject{{"type", fault}}}};
      else {
        result["created"] =
            QJsonObject{{"send", QJsonObject{{"id", "submission"}}}};
        if (fault == u"failure")
          result["created"] = QJsonObject{{"send", QJsonObject{
              {"id", "submission"}, {"undoStatus", "canceled"}}}};
        filed = fault != u"filing";
        if (fault == u"wrongResponse")
          result["accountId"] = "other";
        if (fault != u"filing")
          extra = QJsonArray{
              "Email/set",
              QJsonObject{
                  {"accountId", account},
                  {"updated", QJsonObject{{emailId, QJsonValue::Null}}}},
              tag};
      }
    } else if (method == u"Email/query") {
      valid &= args[u"filter"][u"inMailbox"] == sent;
      if (fault == u"sync")
        return {};
      result["ids"] = QJsonArray{};
      result["position"] = 0;
    } else if (method == u"Email/get") {
      valid &= args[u"ids"] == QJsonArray{emailId};
      result["state"] = "mail-state";
      result["list"] = QJsonArray{QJsonObject{
          {"id", emailId},
          {"threadId", "submission-topic"},
          {"messageId", QJsonArray{fault == u"mismatch" ? u"other@example.test"_s
              : message.messageId.mid(1, message.messageId.size() - 2)}},
          {"subject", "Confirmed"},
          {"size", message.mime.size()},
          {"receivedAt", "2026-12-05T08:00:01Z"},
          {"from", QJsonArray{QJsonObject{{"email", message.sender}}}},
          {"to", QJsonArray{QJsonObject{{"email", "to@example.test"}}}},
          {"blobId", fault == u"changed" ? "other" : "blob"},
          {"mailboxIds", fault == u"mixed" ? QJsonObject{{drafts, true}, {"notes", true}}
                                            : QJsonObject{{filed ? sent : drafts, true}}},
          {"keywords", filed ? QJsonObject{} : QJsonObject{{"$draft", true}}}}};
      result["notFound"] = QJsonArray{};
    } else if (method == u"EmailSubmission/query") {
      valid &= args[u"filter"][u"emailIds"] == QJsonArray{emailId};
      result["ids"] =
          fault == u"absent" ? QJsonArray{} : QJsonArray{"submission"};
      result["position"] = 0;
    } else if (method == u"EmailSubmission/get") {
      valid &= args[u"ids"] == QJsonArray{"submission"};
      const QJsonObject status{
          {"delivered", fault == u"failure" ? "no" : "unknown"},
          {"smtpReply", "private provider detail"}};
      result["list"] = QJsonArray{QJsonObject{
          {"id", "submission"},
          {"emailId", fault == u"wrongSubmission" ? "other" : "remote"},
          {"deliveryStatus", QJsonObject{{"hidden@example.test", status}}},
          {"undoStatus", fault == u"canceled" ? "canceled" : "final"}}};
      result["notFound"] = QJsonArray{};
    } else if (method == u"Email/set") {
      valid &= args[u"update"][emailId].toObject() == patch &&
               args[u"ifInState"] == u"mail-state"_s;
      filed = true;
      result["updated"] = QJsonObject{{emailId, QJsonValue::Null}};
    } else {
      valid = false;
      return {};
    }
    QJsonArray responses{QJsonArray{method, result, tag}};
    if (!extra.isEmpty())
      responses.append(extra);
    return json({{"methodResponses", responses}});
  }

  ApiMailAdapter adapter() {
    return ApiMailAdapter(
        [this](const QNetworkRequest &request, const QByteArray &body) {
          return respond(request, body);
        });
  }
  FastmailResult submit() {
    return adapter().submitFastmail(token, account, message, identityId,
                                    [&](const QString &id) {
                                      calls.append("checkpoint");
                                      valid &= id == emailId;
                                      return fault != u"checkpoint";
                                    });
  }
  FastmailResult check() {
    return adapter().checkFastmail(token, account, emailId, message.messageId);
  }
};

FlagTarget flagTarget(const QString &id) {
  const auto hash = QCryptographicHash::hash(id.toUtf8(), QCryptographicHash::Sha256);
  return {qFromBigEndian<quint64>(hash.constData()) & 0x7fffffffffffffffULL, id};
}

struct FlagFixture {
  QString kind;
  QString fault;
  ImapPageRequest page;
  bool valid = true;
  int calls = 0;
  QStringList changed;

  FlagFixture(QString provider, bool seen, bool value, int count = 1)
      : kind(std::move(provider)) {
    page.expectedUidValidity = 1;
    page.folderServerIdentity = kind == gmail ? u"INBOX"_s
                                 : kind == graph ? u"inbox-id"_s : u"primary"_s;
    page.flags = FlagRequest{seen, value, {}};
    for (int i = 1; i <= count; ++i)
      page.flags->targets.append(flagTarget(u"m"_s + QString::number(i)));
  }

  ImapSyncResult run(GCancellable *cancel = nullptr) {
    const ApiMailAdapter adapter([&](const QNetworkRequest &request, const QByteArray &body) {
      ++calls;
      const auto url = request.url();
      const auto host = kind == graph ? u"graph.microsoft.com"_s :
                        kind == gmail ? u"gmail.googleapis.com"_s : u"api.fastmail.com"_s;
      valid &= url.scheme() == u"https" && url.authority() == host &&
               request.rawHeader("Authorization") == "Bearer " + token &&
               request.attribute(QNetworkRequest::RedirectPolicyAttribute) ==
                   QNetworkRequest::ManualRedirectPolicy &&
               !body.contains(token) && !url.toEncoded().contains(token);
      if (fault == u"cancel")
        g_cancellable_cancel(cancel);
      if (fault == u"unauthorized")
        return Reply{401, "private account details"};
      const auto input = QJsonDocument::fromJson(body).object();
      const bool mutation = kind == fastmail
          ? input[u"methodCalls"][0][0] == u"Email/set"_s : !body.isEmpty();
      if (mutation)
        valid &= request.attribute(QNetworkRequest::DoNotBufferUploadDataAttribute).toBool();
      if (kind == gmail)
        return google(url, input);
      if (kind == graph)
        return microsoft(url, input);
      return jmap(url, input);
    });
    return adapter.sync(kind, token, page, cancel, account);
  }

  Reply google(const QUrl &url, const QJsonObject &input) {
    const auto path = url.path().split('/');
    const auto id = path.value(6);
    const auto &flags = *page.flags;
    const auto label = flags.seen ? u"UNREAD"_s : u"STARRED"_s;
    const bool add = flags.seen != flags.value;
    const QUrlQuery query(url);
    valid &= url.path().startsWith(u"/gmail/v1/users/me/messages/") &&
             query.queryItemValue("fields") == u"id,labelIds";
    QJsonArray labels{"INBOX", "Label_3"};
    if (input.isEmpty()) {
      valid &= query.queryItemValue("format") == u"minimal" && path.size() == 7;
      if ((fault == u"already") == add)
        labels.append(label);
      if (fault == u"moved")
        labels.removeFirst();
    } else {
      const auto field = add ? u"addLabelIds"_s : u"removeLabelIds"_s;
      valid &= path.last() == u"modify" && input == QJsonObject{{field, QJsonArray{label}}};
      changed.append(id);
      if (fault == u"partial" && id == u"m2")
        return {403, "private account details"};
      if (fault == u"quota")
        return {403, R"({"error":{"errors":[{"reason":"userRateLimitExceeded"}]}})"};
      if (fault == u"lost")
        return {};
      if (add != (fault == u"unconfirmed"))
        labels.append(label);
    }
    return json({{"id", id}, {"labelIds", labels}});
  }

  Reply microsoft(const QUrl &url, const QJsonObject &input) {
    const auto requests = input[u"requests"].toArray();
    const auto &flags = *page.flags;
    const QJsonObject patch = flags.seen
        ? QJsonObject{{"isRead", flags.value}}
        : QJsonObject{{"flag", QJsonObject{{"flagStatus", flags.value ? "flagged" : "notFlagged"}}}};
    valid &= url.path() == u"/v1.0/$batch" && !requests.isEmpty() && requests.size() <= 20;
    QJsonArray responses;
    for (const auto &item : requests) {
      const QUrl path(item[u"url"].toString());
      const auto id = path.path().section('/', -1);
      valid &= item[u"method"] == u"PATCH"_s && item[u"body"] == patch &&
               item[u"headers"][u"Content-Type"] == u"application/json"_s &&
               item[u"headers"][u"Prefer"] == u"IdType=\"ImmutableId\""_s &&
               path.path().startsWith(u"/me/mailFolders/inbox-id/messages/") &&
               !path.query().contains("body");
      changed.append(id);
      auto body = patch;
      body["parentFolderId"] = fault == u"unconfirmed" ? "other" : "inbox-id";
      body["id"] = id;
      const auto status = fault == u"partial" && id == u"m2" ? 403 : 200;
      const auto key = fault == u"duplicate" ? QJsonValue("1") : item[u"id"];
      responses.prepend(QJsonObject{{"id", key}, {"status", status}, {"body", body}});
    }
    return fault == u"lost" ? Reply{} : json({{"responses", responses}});
  }

  Reply jmap(const QUrl &url, const QJsonObject &input) {
    if (url.path() == u"/jmap/session") {
      Fixture session;
      session.readOnly = fault == u"readonly";
      session.wrongAccount = fault == u"account";
      return session.jmap(url, {});
    }
    const auto call = input[u"methodCalls"][0].toArray();
    const auto method = call.at(0).toString();
    const auto args = call.at(1).toObject();
    const auto &flags = *page.flags;
    valid &= url.path() == u"/jmap/api/" && args[u"accountId"] == account &&
             input[u"using"].toArray().size() == 2 && call.at(2) == u"mail"_s;
    QJsonObject output{{"accountId", account}};
    if (method == u"Mailbox/get") {
      const QJsonObject rights{{"mayReadItems", true}, {"maySetSeen", flags.seen},
                                {"maySetKeywords", !flags.seen}};
      output["list"] = QJsonArray{QJsonObject{{"id", "primary"}, {"name", "Inbox"}, {"myRights", rights}},
                                  QJsonObject{{"id", "locked"}, {"name", "Other"}, {"myRights", QJsonObject{}}},
                                  QJsonObject{{"id", "n"}, {"name", "Notes"}, {"myRights", rights}}};
      output["notFound"] = QJsonArray{};
    } else if (method == u"Email/get") {
      valid &= args[u"properties"].toArray() == QJsonArray{"id", "mailboxIds"};
      QJsonArray list;
      for (const auto &id : args[u"ids"].toArray()) {
        QJsonObject boxes{{"primary", true}};
        if (fault == u"partial" && id == u"m2"_s)
          boxes["locked"] = true;
        if (fault == u"notes")
          boxes["n"] = true;
        list.append(QJsonObject{{"id", id}, {"mailboxIds", boxes}});
      }
      output["list"] = list;
      output["notFound"] = QJsonArray{};
      output["state"] = "known-state";
    } else if (method == u"Email/set") {
      valid &= args[u"ifInState"] == u"known-state"_s && args.size() == 3;
      const auto key = flags.seen ? u"keywords/$seen"_s : u"keywords/$flagged"_s;
      const auto value = flags.value ? QJsonValue(true) : QJsonValue::Null;
      const auto changes = args[u"update"].toObject();
      QJsonObject updated;
      for (const auto &id : changes.keys()) {
        changed.append(id);
        valid &= changes.value(id) == QJsonObject{{key, value}};
        updated[id] = QJsonValue::Null;
      }
      if (fault == u"lost")
        return {};
      output["updated"] = updated;
      if (fault == u"unconfirmed")
        output["notUpdated"] = QJsonObject{{"m1", QJsonObject{{"type", "forbidden"}}}};
    } else
      valid = false;
    return json({{"methodResponses", QJsonArray{QJsonArray{method, output, "mail"}}}});
  }
};

const auto archiveLabel = u"hyprshelld_archive"_s;

// Keep the simulated server state across a move and its inverse, including
// changes whose acknowledgement is lost on the way back.
struct MoveFixture {
  QString kind;
  QString fault;
  ImapPageRequest page;
  QHash<QString, QStringList> memberships;
  QHash<QString, QString> keywords;
  QStringList writes;
  int calls = 0;
  bool valid = true;

  MoveFixture(const QString &provider, const QString &action, int count = 1)
      : kind(provider) {
    const bool google = kind == gmail;
    const auto inbox = google ? u"INBOX"_s : u"inbox"_s;
    const auto trash = google ? u"TRASH"_s : u"trash"_s;
    page.expectedUidValidity = 1;
    const auto junk = google ? u"SPAM"_s : u"junk"_s;
    page.folderServerIdentity = action == u"restore" ? trash
                               : action == u"not-junk" ? junk : inbox;
    const auto destination = action == u"archive" ? (google ? archiveLabel : u"archive"_s)
                           : action == u"trash" ? trash
                           : action == u"junk" ? junk
                           : action == u"restore" || action == u"not-junk" ? inbox : u"Label_2"_s;
    page.move = MoveRequest{destination, 1, action, {}};
    for (int i = 1; i <= count; ++i) {
      const auto target = flagTarget(u"m"_s + QString::number(i));
      page.move->targets.append(MoveTarget{target.uid, target.nativeId});
      auto &labels = memberships[target.nativeId];
      labels << page.folderServerIdentity;
      if (kind == fastmail && (action == u"junk" || action == u"not-junk"))
        keywords.insert(target.nativeId, action == u"junk" ? u"$notjunk"_s : u"$junk"_s);
      if (kind != graph && action != u"restore")
        labels << u"Label_9"_s;
      if (google)
        labels << u"STARRED"_s << u"UNREAD"_s;
      labels.sort();
    }
  }

  ImapSyncResult run(GCancellable *cancel = nullptr) {
    const ApiMailAdapter adapter([&](const QNetworkRequest &request, const QByteArray &body) {
      ++calls;
      const auto url = request.url();
      const auto host = kind == graph ? u"graph.microsoft.com"_s :
                        kind == gmail ? u"gmail.googleapis.com"_s : u"api.fastmail.com"_s;
      valid &= url.scheme() == u"https" && url.authority() == host &&
               request.rawHeader("Authorization") == "Bearer " + token &&
               request.attribute(QNetworkRequest::RedirectPolicyAttribute) ==
                   QNetworkRequest::ManualRedirectPolicy &&
               !body.contains(token) && !body.contains("destroy") &&
               !body.contains("DELETE") && !body.contains("hyprshelld_archive") &&
               !url.toEncoded().contains("hyprshelld_archive");
      const auto input = QJsonDocument::fromJson(body).object();
      const bool mutation = kind == fastmail
          ? input[u"methodCalls"][0][0] == u"Email/set"_s
          : !body.isEmpty() && input[u"requests"][0][u"method"] != u"GET"_s;
      if (mutation)
        valid &= request.attribute(QNetworkRequest::DoNotBufferUploadDataAttribute).toBool();
      const auto reply = kind == gmail ? google(url, input) :
                         kind == graph ? microsoft(url, input) : jmap(url, input);
      if (mutation && fault == u"lost")
        return Reply{};
      if (mutation && fault == u"cancel")
        g_cancellable_cancel(cancel);
      return reply;
    });
    return adapter.sync(kind, token, page, cancel, account);
  }

  void reverse(const MoveResult &result) {
    auto &move = *page.move;
    std::swap(move.destination, page.folderServerIdentity);
    move.action = "undo";
    move.targets.clear();
    for (const auto &receipt : result.confirmed)
      move.targets.append(MoveTarget{receipt.newUid, receipt.nativeId,
                                     receipt.after, receipt.before});
  }

  Reply google(const QUrl &url, const QJsonObject &input) {
    const auto path = url.path().split('/');
    const auto id = path.value(6);
    const QUrlQuery query(url);
    valid &= url.path().startsWith(u"/gmail/v1/users/me/messages/") &&
             query.queryItemValue("fields") == u"id,labelIds" && memberships.contains(id);
    auto &labels = memberships[id];
    if (input.isEmpty()) {
      valid &= query.queryItemValue("format") == u"minimal" && path.size() == 7;
    } else {
      valid &= path.last() == u"modify";
      writes.append(id);
      if (fault == u"partial" && id == u"m2")
        return {403, "private provider details"};
      for (const auto &tag : input[u"removeLabelIds"].toArray())
        valid &= labels.removeOne(tag.toString());
      for (const auto &tag : input[u"addLabelIds"].toArray())
        labels.append(tag.toString());
      labels.sort();
      if (fault == u"invalid")
        return json({{"id", "different"}, {"labelIds", QJsonArray::fromStringList(labels)}});
    }
    QJsonObject item{{"id", id}};
    if (!labels.isEmpty())
      item["labelIds"] = QJsonArray::fromStringList(labels);
    return json(item);
  }

  Reply microsoft(const QUrl &url, const QJsonObject &input) {
    if (url.path().startsWith(u"/v1.0/me/mailFolders/")) {
      const auto folder = url.path().section('/', -1);
      valid &= input.isEmpty() && QUrlQuery(url).queryItemValue("$select") == u"id" &&
               (folder == u"inbox" || folder == u"junkemail");
      return json({{"id", folder == u"inbox" ? u"inbox"_s : u"junk"_s}});
    }
    const bool report = page.move->action == u"junk" || page.move->action == u"not-junk";
    const auto requests = input[u"requests"].toArray();
    valid &= url.path() == u"/v1.0/$batch" && !requests.isEmpty() && requests.size() <= 20;
    QJsonArray responses;
    for (const auto &item : requests) {
      const QUrl path(item[u"url"].toString());
      const auto source = u"/me/mailFolders/"_s + page.folderServerIdentity + u"/messages/";
      valid &= item[u"headers"][u"Prefer"] == u"IdType=\"ImmutableId\""_s;
      if (item[u"method"] == u"GET"_s) {
        const auto id = path.path().section('/', -1);
        valid &= report && path.path() == source + id && item[u"body"].isUndefined() &&
                 QUrlQuery(path).queryItemValue("$select") == u"id,parentFolderId,isDraft";
        const QJsonObject message{{"id", id}, {"isDraft", fault == u"draft"},
                                  {"parentFolderId", memberships.value(id).value(0)}};
        responses.prepend(QJsonObject{{"id", item[u"id"]}, {"status", 200}, {"body", message}});
        continue;
      }
      const auto id = path.path().section('/', -2, -2);
      const auto &to = page.move->destination;
      const auto expected = report
          ? QJsonObject{{"IsMessageMoveRequested", true},
                        {"ReportAction", page.move->action == u"junk" ? u"junk"_s : u"notJunk"_s}}
          : QJsonObject{{"destinationId", to}};
      const auto route = report ? u"/me/messages/"_s + id + u"/reportMessage" : source + id + u"/move";
      valid &= item[u"method"] == u"POST"_s && item[u"body"] == expected &&
               path.path() == route && QUrlQuery(path).queryItemValue("$select") == u"id,parentFolderId";
      writes.append(id);
      int code = report ? 200 : 201;
      if (fault == u"partial" && id == u"m2")
        code = 403;
      else if (!memberships.value(id).contains(page.folderServerIdentity))
        code = 404;
      else
        memberships[id] = QStringList{to};
      const auto key = fault == u"duplicate" ? QJsonValue("1") : item[u"id"];
      const QJsonObject message{{"id", id}, {"parentFolderId", fault == u"invalid" ? u"other"_s : to}};
      responses.prepend(QJsonObject{{"id", key}, {"status", code}, {"body", message}});
    }
    return json({{"responses", responses}});
  }

  Reply jmap(const QUrl &url, const QJsonObject &input) {
    if (url.path() == u"/jmap/session") {
      Fixture session;
      session.readOnly = fault == u"readonly";
      session.wrongAccount = fault == u"account";
      return session.jmap(url, {});
    }
    const auto call = input[u"methodCalls"][0].toArray();
    const auto method = call.at(0).toString();
    const auto args = call.at(1).toObject();
    valid &= url.path() == u"/jmap/api/" && args[u"accountId"] == account && call.at(2) == u"mail"_s;
    QJsonObject output{{"accountId", account}};
    if (method == u"Mailbox/get") {
      QJsonArray boxes;
      for (const auto &id : QStringList{"inbox", "archive", "trash", "junk", "Label_2", "Label_9"}) {
        const QJsonObject rights{{"mayReadItems", true},
                                 {"maySetKeywords", !(fault == u"keywords" && id == u"Label_9")},
                                 {"mayRemoveItems", !(fault == u"remove" && id == u"Label_9")},
                                 {"mayAddItems", !(fault == u"add" && id == u"trash")}};
        auto name = id;
        if ((fault == u"notes" && id == u"Label_9") ||
            (fault == u"destination" && id == u"Label_2") ||
            (fault == u"source" && id == u"inbox"))
          name = "Notes";
        boxes.append(QJsonObject{{"id", id}, {"name", name}, {"role", id}, {"myRights", rights}});
        if (id == u"Label_9") {
          boxes.append(QJsonObject{{"id", "n"}, {"name", "My Notes"}, {"role", "xnotes"}, {"myRights", rights}});
          boxes.append(QJsonObject{{"id", "child"}, {"name", "Shopping"}, {"parentId", "n"}, {"myRights", rights}});
        }
      }
      output["list"] = boxes;
      output["notFound"] = QJsonArray{};
    } else if (method == u"Email/get") {
      valid &= args[u"properties"].toArray() == QJsonArray{"id", "mailboxIds"};
      QJsonArray list;
      for (const auto &id : args[u"ids"].toArray()) {
        QJsonObject boxes;
        for (const auto &box : memberships.value(id.toString()))
          boxes[box] = true;
        list.append(QJsonObject{{"id", id}, {"mailboxIds", boxes}});
      }
      output["list"] = list;
      output["notFound"] = QJsonArray{};
      output["state"] = "known-state";
    } else if (method == u"Email/set") {
      valid &= args[u"ifInState"] == u"known-state"_s && args.size() == 3;
      if (fault == u"stale")
        return json({{"methodResponses", QJsonArray{QJsonArray{
            "error", QJsonObject{{"type", "stateMismatch"}}, "mail"}}}});
      const auto changes = args[u"update"].toObject();
      QJsonObject updated, rejected;
      for (const auto &id : changes.keys()) {
        writes.append(id);
        if (fault == u"partial" && id == u"m2") {
          rejected[id] = QJsonObject{{"type", "forbidden"}};
          continue;
        }
        auto &ids = memberships[id];
        auto patch = changes.value(id).toObject();
        if (keywords.contains(id)) {
          const auto key = page.move->action == u"junk" ? u"$junk"_s : u"$notjunk"_s;
          valid &= patch.take(u"keywords/"_s + key) == true;
          valid &= patch.take(u"keywords/"_s + keywords.value(id)).isNull();
          keywords[id] = key;
        }
        for (auto it = patch.constBegin(); it != patch.constEnd(); ++it) {
          valid &= it.key().startsWith(u"mailboxIds/");
          const auto box = it.key().section('/', -1);
          if (it.value().isNull())
            valid &= ids.removeOne(box);
          else {
            valid &= it.value() == true;
            ids.append(box);
          }
        }
        ids.sort();
        updated[id] = QJsonValue::Null;
      }
      if (fault != u"invalid")
        output["updated"] = updated;
      output["notUpdated"] = rejected;
    } else
      valid = false;
    return json({{"methodResponses", QJsonArray{QJsonArray{method, output, "mail"}}}});
  }
};

} // namespace

class ApiMailTest final : public QObject {
  Q_OBJECT
private slots:
  void moveMessages_data() {
    QTest::addColumn<QString>("kind");
    QTest::addColumn<QString>("action");
    for (const auto &kind : {gmail, graph, fastmail}) {
      for (const auto &action : QStringList{"archive", "move", "trash", "restore"})
        QTest::newRow(qPrintable(kind + u'-' + action)) << kind << action;
    }
  }

  void moveMessages() {
    QFETCH(QString, kind);
    QFETCH(QString, action);
    MoveFixture fixture(kind, action, 50);
    const auto initial = fixture.memberships;
    const auto result = fixture.run();
    QVERIFY(fixture.valid);
    QCOMPARE(result.status, Status::Ready);
    QVERIFY(!result.move.uncertain && !result.move.permissionDenied);
    QCOMPARE(result.move.confirmed.size(), 50);
    QCOMPARE(fixture.writes.size(), 50);
    for (const auto &receipt : result.move.confirmed) {
      QCOMPARE(receipt.uid, flagTarget(receipt.nativeId).uid);
      QCOMPARE(receipt.uid, receipt.newUid);
      const auto current = fixture.memberships.value(receipt.nativeId);
      if (kind == gmail && action == u"archive")
        QVERIFY(!current.contains("INBOX") && receipt.after.contains(archiveLabel));
      else
        QVERIFY(current.contains(fixture.page.move->destination));
      QVERIFY(!current.contains(fixture.page.folderServerIdentity));
      QCOMPARE(current.contains("Label_9"),
               kind != graph && action != u"restore" && !(kind == fastmail && action == u"trash"));
      if (kind == gmail)
        QVERIFY(current.contains("UNREAD") && current.contains("STARRED"));
    }
    fixture.reverse(result.move);
    const auto undo = fixture.run();
    QVERIFY(fixture.valid);
    QCOMPARE(undo.status, Status::Ready);
    QCOMPARE(undo.move.confirmed.size(), 50);
    QCOMPARE(fixture.memberships, initial);
    QCOMPARE(fixture.writes.size(), 100);
  }

  void classifyMessages_data() {
    QTest::addColumn<QString>("kind");
    QTest::addColumn<QString>("action");
    for (const auto &kind : {gmail, graph, fastmail})
      for (const auto &action : QStringList{"junk", "not-junk"})
        QTest::newRow(qPrintable(kind + u'-' + action)) << kind << action;
  }

  void classifyMessages() {
    QFETCH(QString, kind);
    QFETCH(QString, action);
    MoveFixture fixture(kind, action, 50);
    const auto result = fixture.run();
    QVERIFY(fixture.valid);
    QCOMPARE(result.status, Status::Ready);
    QCOMPARE(result.move.confirmed.size(), 50);
    QCOMPARE(fixture.writes.size(), 50);
    QVERIFY(!result.move.uncertain && !result.move.permissionDenied);
    for (const auto &receipt : result.move.confirmed) {
      const auto &current = fixture.memberships.value(receipt.nativeId);
      QVERIFY(current.contains(fixture.page.move->destination));
      QVERIFY(!current.contains(fixture.page.folderServerIdentity));
      QCOMPARE(current.contains("Label_9"), kind != graph);
      if (kind == gmail)
        QVERIFY(current.contains("UNREAD") && current.contains("STARRED"));
      if (kind == fastmail)
        QCOMPARE(fixture.keywords.value(receipt.nativeId), action == u"junk" ? "$junk" : "$notjunk");
    }

    MoveFixture partial(kind, action, 3);
    partial.fault = "partial";
    const auto denied = partial.run();
    QVERIFY(partial.valid && denied.move.permissionDenied && !denied.move.uncertain);
    QCOMPARE(denied.move.confirmed.size(), kind == gmail ? 1 : 2);
    QVERIFY(partial.memberships.value("m2").contains(partial.page.folderServerIdentity));
    for (const auto &fault : QStringList{"lost", "invalid"}) {
      MoveFixture interrupted(kind, action);
      interrupted.fault = fault;
      const auto unknown = interrupted.run();
      QVERIFY(interrupted.valid && unknown.move.uncertain && unknown.move.confirmed.isEmpty());
      QCOMPARE(interrupted.writes.size(), 1);
    }
  }

  void refuseStaleOrUnwritableReports() {
    MoveFixture restricted(fastmail, "junk");
    restricted.fault = "keywords";
    QVERIFY(restricted.run().move.permissionDenied);
    QVERIFY(restricted.valid && restricted.writes.isEmpty());
    MoveFixture draft(graph, "junk");
    draft.fault = "draft";
    QVERIFY(draft.run().move.confirmed.isEmpty());
    QVERIFY(draft.valid && draft.writes.isEmpty());
    for (const auto &kind : {gmail, graph, fastmail}) {
      MoveFixture stale(kind, "not-junk");
      stale.memberships["m1"] = QStringList{"Label_2"};
      const auto result = stale.run();
      QVERIFY(stale.valid && stale.writes.isEmpty());
      QVERIFY(result.move.confirmed.isEmpty() && !result.move.uncertain);
      MoveFixture wrongFolder(kind, "junk");
      wrongFolder.page.move->destination = "Label_2";
      QVERIFY(wrongFolder.run().move.confirmed.isEmpty());
      QVERIFY(wrongFolder.valid && wrongFolder.writes.isEmpty());
    }
  }

  void junkHeadersIncludeAliasCopies() {
    for (const auto &kind : {gmail, graph, fastmail}) {
      Fixture fixture;
      fixture.inJunk = true;
      const auto adapter = fixture.adapter(kind == gmail ? "gmail.googleapis.com"
                                          : kind == graph ? "graph.microsoft.com" : "api.fastmail.com");
      ImapPageRequest page;
      page.role = "junk";
      const auto junk = adapter.sync(kind, token, page, nullptr, account);
      QCOMPARE(junk.status, Status::Ready);
      QVERIFY(junk.selectedFolder && junk.selectedFolder->specialUse == Role::Junk);
      QCOMPARE(junk.messages.size(), 1);
      QVERIFY(junk.messages.first().systemFlags & ImapMessageJunk);
      if (kind == gmail)
        QCOMPARE(QUrlQuery(fixture.urls.at(fixture.urls.size() - 2))
                     .queryItemValue("includeSpamTrash"), "true");
      if (kind != graph) {
        page.role.clear();
        page.folderServerIdentity = kind == gmail ? "Label_7" : "alias";
        const auto alias = adapter.sync(kind, token, page, nullptr, account);
        QCOMPARE(alias.status, Status::Ready);
        QCOMPARE(alias.messages.size(), 1);
        QVERIFY(alias.messages.first().systemFlags & ImapMessageJunk);
        MoveFixture stale(kind, "trash");
        stale.memberships["m1"].append(kind == gmail ? "SPAM" : "junk");
        QVERIFY(stale.run().move.confirmed.isEmpty());
        QVERIFY(stale.valid && stale.writes.isEmpty());
      }
      QVERIFY(fixture.validRequests);
    }
  }

  void junkFromAnAliasClearsInbox() {
    for (const auto &kind : {gmail, fastmail}) {
      MoveFixture alias(kind, "junk");
      const auto inbox = alias.page.folderServerIdentity;
      alias.page.folderServerIdentity = "Label_2";
      alias.memberships["m1"].append("Label_2");
      const auto result = alias.run();
      QVERIFY(alias.valid);
      QCOMPARE(result.status, Status::Ready);
      const auto labels = alias.memberships.value("m1");
      QVERIFY(labels.contains(alias.page.move->destination));
      QVERIFY(!labels.contains(inbox));
      QVERIFY(labels.contains("Label_9"));
      QCOMPARE(labels.contains("Label_2"), kind == gmail);
    }
  }

  void moveFailuresAndRecovery() {
    for (const auto &kind : {gmail, graph, fastmail}) {
      MoveFixture partial(kind, "move", 3);
      partial.fault = "partial";
      const auto result = partial.run();
      QVERIFY(partial.valid);
      QVERIFY(result.status != Status::Ready && result.move.permissionDenied);
      QVERIFY(!result.move.uncertain);
      QCOMPARE(result.move.confirmed.size(), kind == gmail ? 1 : 2);
      for (const auto &receipt : result.move.confirmed)
        QVERIFY(receipt.nativeId != u"m2");
      QVERIFY(!result.diagnosticCode.contains("private"));

      for (const auto &fault : QStringList{"invalid", "lost", "cancel", "before"}) {
        MoveFixture interrupted(kind, "move");
        interrupted.fault = fault;
        auto *cancel = g_cancellable_new();
        if (fault == u"before")
          g_cancellable_cancel(cancel);
        const auto lost = interrupted.run(cancel);
        g_object_unref(cancel);
        QVERIFY(interrupted.valid);
        QVERIFY(lost.status != Status::Ready);
        QVERIFY(lost.move.confirmed.isEmpty());
        QCOMPARE(lost.move.uncertain, fault != u"before");
        QCOMPARE(interrupted.writes.size(), fault == u"before" ? 0 : 1);
        if (fault == u"before")
          QCOMPARE(interrupted.calls, 0);
      }
    }
    MoveFixture duplicate(graph, "trash", 2);
    duplicate.fault = "duplicate";
    const auto result = duplicate.run();
    QVERIFY(result.move.uncertain && result.move.confirmed.isEmpty());
  }

  void movePreflightAndStaleUndo() {
    for (const auto &kind : {gmail, graph, fastmail}) {
      MoveFixture fixture(kind, "archive", 2);
      const auto page = fixture.page;
      const auto rejected = [&] {
        QCOMPARE(fixture.run().status, Status::Invalid);
        QCOMPARE(fixture.calls, 0);
        fixture.page = page;
      };
      fixture.page.move->targets.first().nativeId = "../other";
      rejected();
      ++fixture.page.move->targets.last().uid;
      rejected();
      fixture.page.move->targets.last() = fixture.page.move->targets.first();
      rejected();
      fixture.page.move->targets.clear();
      rejected();
      fixture.page.move->action = "delete";
      rejected();
      fixture.page.move->destination = fixture.page.folderServerIdentity;
      rejected();
      fixture.page.move->destinationValidity = 2;
      rejected();
      fixture.page.flags.emplace();
      rejected();
      fixture.page.body.emplace();
      rejected();
      fixture.page.move->targets[0].expectedMembership = QStringList{"private"};
      rejected();
      MoveFixture oversized(kind, "trash", 51);
      QCOMPARE(oversized.run().status, Status::Invalid);
      QCOMPARE(oversized.calls, 0);

      const auto result = fixture.run();
      QCOMPARE(result.move.confirmed.size(), 2);
      fixture.reverse(result.move);
      // Refuse to overwrite a change made by a second client since the move.
      fixture.memberships["m1"] = QStringList{"Label_2"};
      const auto stale = fixture.run();
      QCOMPARE(stale.status, Status::FolderUnavailable);
      QCOMPARE(stale.move.confirmed.size(), 1);
      QCOMPARE(stale.move.confirmed.first().nativeId, "m2");
      QCOMPARE(fixture.memberships.value("m1"), QStringList{"Label_2"});
    }
  }

  void fastmailNoteMembershipCannotBeChanged() {
    for (const auto &action : QStringList{"trash", "archive", "move", "junk"}) {
      for (const auto &fault : QStringList{"notes", "source"}) {
        MoveFixture blocked(fastmail, action);
        blocked.fault = fault;
        QCOMPARE(blocked.run().status, Status::FolderUnavailable);
        QVERIFY(blocked.valid && blocked.writes.isEmpty());
      }
    }
    MoveFixture destination(fastmail, "move");
    destination.fault = "destination";
    QCOMPARE(destination.run().status, Status::FolderUnavailable);
    QVERIFY(destination.valid && destination.writes.isEmpty());

    for (const auto &mailbox : QStringList{"child", "n", "unlisted"}) {
      MoveFixture mixed(fastmail, "trash", 2);
      mixed.memberships["m1"].append(mailbox);
      const auto original = mixed.memberships["m1"];
      const auto result = mixed.run();
      QCOMPARE(result.status, Status::FolderUnavailable);
      QVERIFY(mixed.valid);
      QCOMPARE(mixed.writes, QStringList{"m2"});
      QCOMPARE(mixed.memberships["m1"], original);
      QCOMPARE(result.move.confirmed.size(), 1);
    }
    MoveFixture undo(fastmail, "trash");
    QVERIFY(undo.run().status == Status::Ready);
    undo.page.folderServerIdentity = "trash";
    undo.page.move->action = "undo";
    undo.page.move->destination = "inbox";
    auto &target = undo.page.move->targets.first();
    target.expectedMembership = QStringList{"trash"};
    target.restoreMembership = QStringList{"Label_9", "inbox"};
    undo.fault = "notes"; // A restored label is now the Notes mailbox.
    QCOMPARE(undo.run().status, Status::FolderUnavailable);
    QCOMPARE(undo.writes.size(), 1);
    QVERIFY(undo.valid);

    FlagFixture flags(fastmail, false, true);
    flags.fault = "notes";
    QCOMPARE(flags.run().status, Status::FolderUnavailable);
    QVERIFY(flags.valid && flags.changed.isEmpty());
  }

  void fastmailNotesAreSeparateFromMail() {
    Fixture fixture;
    const auto adapter = fixture.adapter("api.fastmail.com");
    ImapPageRequest request;
    request.folderServerIdentity = "alias";
    fixture.parentName = "MailNotes";
    const auto ordinary = adapter.sync(fastmail, token, request, nullptr, account);
    QCOMPARE(ordinary.status, Status::Ready);
    QCOMPARE(ordinary.messages.size(), 1);
    auto body = bodyRequest(ordinary);
    fixture.noteMembership = true;
    const auto mixed = adapter.sync(fastmail, token, request, nullptr, account);
    QCOMPARE(mixed.status, Status::Ready);
    QVERIFY(mixed.messages.isEmpty());
    fixture.noteMembership = false;
    fixture.parentName = "Notes";
    fixture.methods.clear();
    const auto protectedBox = adapter.sync(fastmail, token, request, nullptr, account);
    QCOMPARE(protectedBox.status, Status::FolderUnavailable);
    QCOMPARE(protectedBox.folders.size(), 3);
    QCOMPARE(fixture.methods.size(), 1);
    QCOMPARE(adapter.sync(fastmail, token, body, nullptr, account).status, Status::FolderUnavailable);
    QCOMPARE(fixture.methods.size(), 2);
    QVERIFY(fixture.validRequests);
  }

  void fastmailMovesRequireRightsAndExactState() {
    for (const auto &fault : QStringList{"readonly", "account", "remove", "add", "stale"}) {
      MoveFixture fixture(fastmail, "trash");
      fixture.fault = fault;
      const auto result = fixture.run();
      QVERIFY(fixture.valid);
      QVERIFY(result.status != Status::Ready);
      QVERIFY(result.move.confirmed.isEmpty() && !result.move.uncertain);
      QCOMPARE(result.move.permissionDenied, fault != u"account" && fault != u"stale");
      QVERIFY(fixture.writes.isEmpty());
    }
  }

  void gmailFolderMovesKeepUnrelatedLabels() {
    MoveFixture fixture(gmail, "move");
    fixture.page.folderServerIdentity = "Label_9";
    const auto result = fixture.run();
    QCOMPARE(result.status, Status::Ready);
    QVERIFY(fixture.valid);
    auto &tags = fixture.memberships["m1"];
    QVERIFY(tags.contains("INBOX") && tags.contains("Label_2") && !tags.contains("Label_9"));
    fixture.reverse(result.move);
    tags.removeOne("STARRED");
    QCOMPARE(fixture.run().status, Status::Ready);
    QVERIFY(tags.contains("Label_9") && !tags.contains("Label_2") && !tags.contains("STARRED"));
    for (const auto &system : QStringList{"DRAFT", "SENT", "SPAM", "TRASH", "STARRED", "UNREAD"}) {
      MoveFixture invalid(gmail, "move");
      invalid.page.move->destination = system;
      QVERIFY(invalid.run().move.unsupported);
      QVERIFY(invalid.writes.isEmpty());
    }
  }

  void gmailUnlabeledArchiveSupportsBodiesFilesAndFlags() {
    MoveFixture fixture(gmail, "archive");
    fixture.memberships["m1"] = QStringList{"INBOX"};
    const auto archived = fixture.run();
    QCOMPARE(archived.status, Status::Ready);
    QVERIFY(fixture.memberships["m1"].isEmpty());
    fixture.reverse(archived.move);
    QCOMPARE(fixture.run().status, Status::Ready);
    QCOMPARE(fixture.memberships["m1"], QStringList{"INBOX"});

    Fixture server;
    server.unlabeled = true;
    const auto adapter = server.adapter("gmail.googleapis.com");
    ImapPageRequest page;
    page.role = "archive";
    const auto headers = adapter.sync(gmail, token, page);
    QVERIFY(headers.selectedFolder);
    QCOMPARE(headers.selectedFolder->serverIdentity, archiveLabel);
    QCOMPARE(headers.messages.size(), 1);
    const QUrlQuery filter(server.urls.at(1));
    QCOMPARE(filter.queryItemValue("q", QUrl::FullyDecoded),
             QStringLiteral("-in:inbox -in:sent -in:drafts -in:spam -in:trash"));
    QVERIFY(!filter.hasQueryItem("labelIds"));
    auto read = bodyRequest(headers);
    const QJsonObject part{{"mimeType", "text/plain"}, {"body", dataPart("Archived")}};
    const QJsonObject file{{"partId", "1"}, {"mimeType", "text/plain"},
                           {"filename", "report.txt"}, {"body", dataPart("File")}};
    server.readMessage = QJsonObject{
        {"id", "abc"}, {"payload", QJsonObject{{"mimeType", "multipart/mixed"},
                                               {"parts", QJsonArray{part, file}}}}};
    const auto body = adapter.sync(gmail, token, read);
    QCOMPARE(body.body.plainText, "Archived");
    QCOMPARE(body.body.attachments.size(), 1);
    read.body->attachmentId = body.body.attachments.first().id;
    const auto download = adapter.sync(gmail, token, read);
    QVERIFY(download.body.file && *download.body.file == "File");
    QVERIFY(server.validRequests);

    page = {};
    page.folderServerIdentity = archiveLabel;
    page.expectedUidValidity = 1;
    page.flags = FlagRequest{false, true, {flagTarget("abc")}};
    int calls = 0;
    const ApiMailAdapter flagger([&](const QNetworkRequest &request, const QByteArray &bytes) {
      ++calls;
      if (bytes.isEmpty())
        return json({{"id", "abc"}});
      if (!request.url().path().endsWith("/modify") ||
          QJsonDocument::fromJson(bytes).object() != QJsonObject{{"addLabelIds", QJsonArray{"STARRED"}}})
        return Reply{};
      return json({{"id", "abc"}, {"labelIds", QJsonArray{"STARRED"}}});
    });
    QCOMPARE(flagger.sync(gmail, token, page).status, Status::Ready);
    QCOMPARE(calls, 2);
  }

  void changeFlags_data() {
    QTest::addColumn<QString>("kind");
    QTest::addColumn<bool>("seen");
    QTest::addColumn<bool>("value");
    for (const auto &kind : {gmail, graph, fastmail})
      for (bool seen : {true, false})
        for (bool value : {true, false}) {
          const auto name = kind + u'-' + (seen ? value ? u"read"_s : u"unread"_s
                                               : value ? u"star"_s : u"unstar"_s);
          QTest::newRow(qPrintable(name)) << kind << seen << value;
        }
  }

  void changeFlags() {
    QFETCH(QString, kind);
    QFETCH(bool, seen);
    QFETCH(bool, value);
    FlagFixture fixture(kind, seen, value, 50);
    const auto result = fixture.run();
    QVERIFY(fixture.valid);
    QCOMPARE(result.status, Status::Ready);
    QVERIFY(!result.flags.permissionDenied);
    QCOMPARE(result.flags.confirmed.size(), 50);
    QCOMPARE(fixture.changed.size(), 50);
    for (const auto &target : fixture.page.flags->targets) {
      QVERIFY(result.flags.confirmed.contains(target.uid));
      QCOMPARE(fixture.changed.count(target.nativeId), 1);
    }
    QCOMPARE(fixture.calls, kind == graph ? 3 : kind == gmail ? 100 : 4);
    QVERIFY(!result.selectedFolder && result.folders.isEmpty() && result.messages.isEmpty());
  }

  void partialFlagWrites() {
    for (const auto &kind : {gmail, graph, fastmail}) {
      FlagFixture fixture(kind, true, true, 3);
      fixture.fault = "partial";
      const auto result = fixture.run();
      QVERIFY(fixture.valid);
      QVERIFY(result.status != Status::Ready);
      QVERIFY(result.flags.permissionDenied);
      QVERIFY(result.flags.confirmed.contains(flagTarget("m1").uid));
      QVERIFY(!result.flags.confirmed.contains(flagTarget("m2").uid));
      QCOMPARE(result.flags.confirmed.contains(flagTarget("m3").uid), kind != gmail);
      if (kind == fastmail)
        QVERIFY(!fixture.changed.contains("m2"));
      QVERIFY(!result.diagnosticCode.contains("private"));
    }
  }

  void unconfirmedFlagWritesAreNeverReplayed() {
    for (const auto &kind : {gmail, graph, fastmail}) {
      for (const auto *fault : {"unauthorized", "unconfirmed", "lost", "cancel", "before"}) {
        FlagFixture fixture(kind, false, true);
        fixture.fault = QString::fromLatin1(fault);
        auto *cancel = g_cancellable_new();
        if (fixture.fault == u"before")
          g_cancellable_cancel(cancel);
        const auto result = fixture.run(cancel);
        g_object_unref(cancel);
        QVERIFY(fixture.valid);
        QVERIFY(result.status != Status::Ready);
        QVERIFY(result.flags.confirmed.isEmpty());
        if (fixture.fault == u"before")
          QCOMPARE(fixture.calls, 0);
        if (fixture.fault == u"cancel" || fixture.fault == u"before")
          QCOMPARE(result.status, Status::Cancelled);
        if (fixture.fault == u"unauthorized")
          QVERIFY(result.flags.permissionDenied);
        // Graph's first request already carries mutations. The other two
        // providers are still checking mailbox access when cancelled.
        const bool issued = fixture.fault == u"lost" || fixture.fault == u"unconfirmed" ||
                            (kind == graph && fixture.fault == u"cancel");
        QCOMPARE(fixture.changed.size(), issued ? 1 : 0);
      }
    }
    FlagFixture graphBatch(graph, true, false, 2);
    graphBatch.fault = "duplicate";
    const auto invalid = graphBatch.run();
    QVERIFY(invalid.flags.confirmed.isEmpty());
    QCOMPARE(invalid.status, Status::MalformedResponse);
  }

  void flagPreflight() {
    for (const auto *fault : {"account", "readonly"}) {
      FlagFixture fixture(fastmail, false, true);
      fixture.fault = QString::fromLatin1(fault);
      const auto result = fixture.run();
      QVERIFY(result.status != Status::Ready);
      QCOMPARE(result.flags.permissionDenied, fixture.fault == u"readonly");
      QCOMPARE(fixture.calls, 1);
      QVERIFY(fixture.changed.isEmpty());
    }
    FlagFixture google(gmail, false, true);
    google.fault = "already";
    QCOMPARE(google.run().status, Status::Ready);
    google.fault = "moved";
    QCOMPARE(google.run().status, Status::FolderUnavailable);
    QVERIFY(google.changed.isEmpty());
    google.fault = "quota";
    const auto limited = google.run();
    QCOMPARE(limited.status, Status::Offline);
    QVERIFY(!limited.flags.permissionDenied);
  }

  void invalidFlagsNeverLeaveTheEngine() {
    for (const auto &kind : {gmail, graph, fastmail}) {
      FlagFixture fixture(kind, true, false, 2);
      const auto page = fixture.page;
      const auto rejected = [&] {
        const auto result = fixture.run();
        QCOMPARE(result.status, Status::Invalid);
        QVERIFY(result.flags.confirmed.isEmpty());
        QCOMPARE(fixture.calls, 0);
        fixture.page = page;
      };
      fixture.page.flags->targets.last() = flagTarget("../other");
      rejected();
      ++fixture.page.flags->targets.last().uid;
      rejected();
      fixture.page.flags->targets.last() = fixture.page.flags->targets.first();
      rejected();
      fixture.page.body.emplace();
      rejected();
      fixture.page.discoverIdentities = true;
      rejected();
      fixture.page.inventoryOnly = true;
      rejected();
      fixture.page.mode = ImapPageMode::StartingAtUid;
      rejected();
      fixture.page.expectedUidValidity = 2;
      rejected();
      fixture.page.flags->targets.clear();
      rejected();
      FlagFixture oversized(kind, false, false, 51);
      QCOMPARE(oversized.run().status, Status::Invalid);
      QCOMPARE(oversized.calls, 0);
    }
  }

  void pausedApiSubmission_data() {
    QTest::addColumn<QString>("adapter");
    QTest::addColumn<QString>("expected");
    for (const auto &kind : {gmail, graph, fastmail})
      for (const auto *state : {"accepted", "retryable", "unknown"})
        QTest::addRow("%s-%s", qPrintable(kind), state) << kind << QString::fromLatin1(state);
  }

  void pausedApiSubmission() {
    QFETCH(QString, adapter);
    QFETCH(QString, expected);
    namespace Lease = HyprShelld::EmailCredentialLease;
    const auto uuid = [] { return QUuid::createUuid().toString(QUuid::WithoutBraces); };
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    EmailStorage storage(temporary.filePath(u"mail"_s));
    const EmailProfileBinding profile{.profileId = uuid(), .accountId = uuid(),
        .serviceConnectionId = uuid(),
        .providerId = adapter == gmail ? u"google"_s : adapter == graph ? u"microsoft"_s : u"fastmail"_s,
        .displayName = u"Test"_s, .adapterKind = adapter, .bindingReceipt = uuid(),
        .bindingGeneration = 1, .activationState = u"active"_s};
    const ProfileScope scope{profile.profileId, profile.bindingReceipt, 1};
    GmailFixture google;
    GraphFixture outlook;
    FastmailFixture fast;
    fast.engine = true;
    if (expected != u"accepted") {
      google.response = outlook.response = {expected == u"unknown" ? 0 : 429, {}};
      fast.fault = expected == u"unknown" ? u"interrupted"_s : u"rateLimit"_s;
    }
    auto draft = adapter == gmail ? google.draft : outlook.draft;
    if (adapter == fastmail) {
      draft = {};
      draft.to = fast.message.recipients.at(0);
      draft.bcc = fast.message.recipients.at(1);
      draft.subject = u"Confirmed"_s;
      draft.plainBody = u"Test body"_s;
      draft.identityAddress = fast.message.sender;
    }
    const auto sender = HyprShelld::EmailIdentity::make(
        adapter == gmail ? u"gmail" : adapter == graph ? u"graph-user" : u"alias", draft.identityAddress);
    QVERIFY(sender.has_value());
    draft.draftId = uuid();
    draft.identitySpecified = true;
    draft.identityId = sender->id;
    draft.attachments = QVector<DraftAttachment>{{uuid(), u"proof.txt"_s, "test"_ba}};
    QVERIFY(storage.open().ok());
    auto settings = storage.snapshot();
    settings.preferences.undoSendSeconds = 0;
    QVERIFY(storage.setPreferences(settings.revision, settings.preferences).ok());
    QVERIFY(storage.reconcileProfile(profile).ok());
    QVERIFY(storage.replaceIdentities(scope, {*sender}, true).ok());
    QVERIFY(storage.saveDraft(scope, draft).ok());
    const auto key = storage.queueDraft(scope, {draft.draftId, 1}).entry.outboxId;
    QVERIFY(!key.isEmpty());

    // Pause after the request is committed to the transport, before the server answers.
    int pauses = 0;
    ApiMailAdapter transport([&](const QNetworkRequest &request, const QByteArray &body) {
      if (request.url().path().endsWith(u"/send") || body.contains("EmailSubmission/set")) {
        auto paused = profile;
        paused.activationState = u"pause-unconfirmed"_s;
        if (storage.reconcileProfile(paused).ok())
          ++pauses;
      }
      return adapter == gmail ? google.respond(request, body)
             : adapter == graph ? outlook.respond(request, body) : fast.respond(request, body);
    });
    const auto lease = [&](Lease::Request request, int) {
      EmailCredentialLeaseResult grant;
      grant.granted = request.role == u"api";
      grant.requestId = request.requestId;
      grant.profileId = request.profileId;
      grant.role = request.role;
      grant.bindingGeneration = request.bindingGeneration;
      grant.bindingReceipt = request.bindingReceipt;
      grant.endpoint = Lease::mailApiEndpoint(profile.adapterKind);
      grant.audience = Lease::canonicalEndpointAuthority(grant.endpoint, grant.role);
      grant.loginName = adapter == fastmail ? account : u"1234567890"_s;
      grant.secret = SecureLeaseBytes(token);
      grant.expiresAtUnixMs = QDateTime::currentMSecsSinceEpoch() + 120000;
      return grant;
    };
    ImapSyncCoordinator worker(storage, {
        .acquireLease = lease,
        .apiSync = [](const auto &, const auto &, const auto &, auto *) { return ImapSyncResult{}; },
        .submissionAdapter = transport}, {});
    std::optional<EmailSyncOutcome> done;
    QVERIFY(worker.request(profile, [&](auto result) { done = std::move(result); },
                           {.id = u"sent"_s,
                            .submission = OutboxOperation{key, OutboxOperation::Action::Send, {}}}));
    QTRY_VERIFY(done.has_value());
    QCOMPARE(pauses, 1);
    QCOMPARE(done->submissionState, expected);
    const auto pause = storage.prepareProfilePause(scope.profileId, scope.bindingReceipt, 7);
    QVERIFY(pause.ok());
    QCOMPARE(pause.safeToStop, expected != u"unknown");
  }

  void confirmedGmailSend_data() {
    QTest::addColumn<QString>("fault");
    QTest::addColumn<QString>("state");
    QTest::newRow("confirmed") << QString{} << u"complete"_s;
    QTest::newRow("scheduled") << u"scheduled"_s << u"complete"_s;
    QTest::newRow("alias-revoked") << u"revoked"_s << u"user-action"_s;
    QTest::newRow("quota") << u"quota"_s << u"retryable"_s;
    QTest::newRow("lost-reply") << u"lost"_s << u"unknown"_s;
    QTest::newRow("wrong-sender") << u"sender"_s << u"accepted"_s;
    QTest::newRow("delayed-filing") << u"wrongFolder"_s << u"accepted"_s;
  }

  void confirmedGmailSend() { confirmedSend<GmailFixture>(); }
  void confirmedGraphSend_data() { confirmedGmailSend_data(); }
  void confirmedGraphSend() { confirmedSend<GraphFixture>(); }

private:
  template <typename Provider>
  void confirmedSend() {
    constexpr bool microsoft = std::is_same_v<Provider, GraphFixture>;
    QFETCH(QString, fault);
    QFETCH(QString, state);
    namespace Lease = HyprShelld::EmailCredentialLease;
    const auto uuid = [] { return QUuid::createUuid().toString(QUuid::WithoutBraces); };
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const bool scheduled = fault == u"scheduled";
    qint64 now = QDateTime::currentMSecsSinceEpoch();
    EmailStorage storage(temporary.filePath(u"mail"_s), {}, [&] { return now; });
    const EmailProfileBinding profile{.profileId = uuid(), .accountId = uuid(),
        .serviceConnectionId = uuid(), .providerId = microsoft ? u"microsoft"_s : u"google"_s,
        .displayName = u"Test"_s, .adapterKind = microsoft ? graph : gmail, .bindingReceipt = uuid(),
        .bindingGeneration = 1, .activationState = u"active"_s, .backgroundEnabled = scheduled};
    const ProfileScope scope{profile.profileId, profile.bindingReceipt, 1};
    Provider fixture;
    fixture.fault = fault;
    if (fault == u"lost")
      fixture.response = {0, {}};
    if (fault == u"quota")
      fixture.response = {429, {}};
    auto &draft = fixture.draft;
    draft.draftId = uuid();
    draft.identitySpecified = true;
    draft.attachments = QVector<DraftAttachment>{{uuid(), u"proof.txt"_s, "test"_ba}};
    const auto sender = HyprShelld::EmailIdentity::make(
        microsoft ? u"graph-user" : u"gmail", draft.identityAddress);
    QVERIFY(sender.has_value());
    draft.identityId = sender->id;
    QVERIFY(storage.open().ok());
    // Keep immediate sends independent of the Undo countdown.
    auto settings = storage.snapshot();
    settings.preferences.undoSendSeconds = 0;
    QVERIFY(storage.setPreferences(settings.revision, settings.preferences).ok());
    QVERIFY(storage.reconcileProfile(profile).ok());
    QVERIFY(storage.replaceIdentities(scope, {*sender}, true).ok());
    QVERIFY(storage.saveDraft(scope, draft).ok());
    const auto key = storage.queueDraft(scope, {draft.draftId, 1}).entry.outboxId;
    QVERIFY(!key.isEmpty());

    auto engine = QDBusConnection::connectToBus(QDBusConnection::SessionBus, uuid());
    auto app = QDBusConnection::connectToBus(QDBusConnection::SessionBus, uuid());
    const auto disconnectBuses = qScopeGuard([&] {
      app.unregisterService(u"org.hyprshelld.EmailApp1"_s);
      engine.unregisterService(QString::fromLatin1(emailBusName));
      QDBusConnection::disconnectFromBus(engine.name());
      QDBusConnection::disconnectFromBus(app.name());
    });
    QVERIFY(app.registerService(u"org.hyprshelld.EmailApp1"_s));
    QVERIFY(engine.registerService(QString::fromLatin1(emailBusName)));
    const auto lease = [&](Lease::Request request, int) {
      EmailCredentialLeaseResult grant;
      grant.granted = request.role == u"api";
      grant.requestId = request.requestId;
      grant.profileId = request.profileId;
      grant.role = request.role;
      grant.bindingGeneration = request.bindingGeneration;
      grant.bindingReceipt = request.bindingReceipt;
      grant.endpoint = Lease::mailApiEndpoint(profile.adapterKind);
      grant.audience = Lease::canonicalEndpointAuthority(grant.endpoint, grant.role);
      grant.loginName = u"1234567890"_s;
      grant.secret = SecureLeaseBytes(token);
      grant.expiresAtUnixMs = QDateTime::currentMSecsSinceEpoch() + 120000;
      return grant;
    };
    const auto run = [&](bool recovery) {
      ImapSyncCoordinator worker(storage, {
          .acquireLease = lease,
          .apiSync = [&](const QString &kind, const EmailCredentialLeaseResult &grant,
                         const ImapPageRequest &page, GCancellable *cancel) {
            return fixture.adapter().sync(kind, grant.secret.bytes(), page, cancel, grant.loginName);
          },
          .submissionAdapter = fixture.adapter()}, {});
      EmailEngineService service(storage, nullptr, [&](const QString &owner) {
        return owner == app.baseService();
      });
      service.setSyncRuntime([&](auto binding, auto target, auto done) {
        return worker.request(binding, std::move(done), target);
      }, [&](auto id) { worker.cancel(id); });
      Email1Adaptor adaptor(&service);
      const auto path = QString::fromLatin1(emailObjectPath);
      QVERIFY(engine.registerObject(path, &service, QDBusConnection::ExportAdaptors));
      const auto unregister = qScopeGuard([&] { engine.unregisterObject(path); });
      HyprShelld::EmailClient client(app, nullptr, [&](const auto &, const QString &owner) {
        return owner == engine.baseService();
      });
      client.start();
      QTRY_VERIFY(client.available());
      client.selectProfile(profile.profileId);
      QTRY_VERIFY(!client.busy());
      const auto account = client.profiles().first().toMap();
      QCOMPARE(account["sendingProvider"].toString(), microsoft ? "Microsoft" : "Gmail");
      const auto handle = account["draftScope"].toString();
      QSignalSpy replies(&client, &HyprShelld::EmailClient::draftFinished);
      QVariantMap result;
      const auto call = [&](const QString &op, const QVariantMap &values, bool success = true) {
        QTRY_VERIFY(!client.busy());
        client.requestDraft(op, handle, values);
        QTRY_COMPARE(replies.size(), 1);
        const auto reply = replies.takeFirst();
        const auto error = reply.at(3).toString();
        QVERIFY2(error.isEmpty() == success, qPrintable(op + u" " + error));
        result = reply.at(2).toMap();
      };
      const QVariantMap action{{"outboxId", key}};
      call("outbox", {{"offset", 0}});
      const auto rows = result["items"].toList();
      QCOMPARE(rows.size(), 1);
      const auto entry = rows.first().toMap();
      QVERIFY(!entry.contains("bcc"));
      QCOMPARE(entry["canCheck"].toBool(), recovery);
      QCOMPARE(entry["canSend"].toBool(), !recovery);
      if (recovery) {
        call("reviewOutbox", action, false);
        call("retryOutbox", action, false);
        if (fault == u"lost") {
          fixture.fault = "absent";
          call("checkSubmission", action);
          QCOMPARE(result["state"].toString(), "unknown");
          QVERIFY(!storage.retryOutbox(scope, key).ok());
        }
        fixture.fault.clear();
        call("checkSubmission", action);
        QCOMPARE(result["state"].toString(), "complete");
      } else {
        call("reviewOutbox", action);
        QCOMPARE(result["identityAddress"].toString(), sender->address);
        QCOMPARE(result["bcc"].toString(), draft.bcc);
        QCOMPARE(result["attachmentCount"].toUInt(), 1U);
        const QVariantMap send{{"outboxId", key}, {"confirmation", result["confirmation"]}};
        QVERIFY(fixture.calls.isEmpty());
        if (!microsoft && fault == u"revoked")
          fixture.profile.identities.removeLast();
        if (scheduled) {
          service.setSyncConditions({.online = true});
          const auto due = (now / 60000 + 60) * 60000;
          const QVariantMap schedule{{"outboxId", key}, {"confirmation", send["confirmation"]},
                                     {"scheduleId", QString{}}, {"scheduledUtcMs", due}, {"timeZone", "UTC"}};
          call("scheduleOutbox", schedule);
          QCOMPARE(result["outboxId"].toString(), key);
          call("scheduleOutbox", schedule, false);
          call("sendOutbox", send, false);
          QVERIFY(fixture.calls.isEmpty());
          QSignalSpy delivery(&service, &EmailEngineService::OutboxChanged);
          now = due;
          emit service.SnapshotChanged(storage.snapshot().revision);
          emit service.SnapshotChanged(storage.snapshot().revision);
          QTRY_COMPARE_WITH_TIMEOUT(delivery.size(), 2, 15000);
        } else {
          call("sendOutbox", send);
          QCOMPARE(result["state"].toString(), state);
          call("sendOutbox", send, false);
        }
      }
    };
    run(false);
    if (QTest::currentTestFailed())
      return;
    if (state == u"accepted" || state == u"unknown") {
      storage.close();
      QVERIFY(storage.open().ok());
      run(true);
      if (QTest::currentTestFailed())
        return;
    }
    QVERIFY(fixture.profile.validRequests);
    QCOMPARE(fixture.calls.count("send"), fault == u"revoked" ? 0 : 1);
    if constexpr (microsoft) {
      QVERIFY(fixture.calls.contains("me"));
      QCOMPARE(fixture.calls.count("reply"), fault == u"revoked" ? 0 : 1);
      QCOMPARE(fixture.calls.count("draft"), fault == u"revoked" ? 0 : 1);
    }
    if (fault == u"revoked" || fault == u"quota") {
      const auto pending = storage.listOutbox(scope, 0);
      QCOMPARE(pending.entries.size(), 1);
      QCOMPARE(pending.entries.first().state, state);
      QVERIFY(!pending.entries.first().canSend);
      return;
    }
    if constexpr (microsoft) {
      QVERIFY(fixture.calls.contains("sent"));
    } else {
      QCOMPARE(fixture.posted["threadId"].toString(), "discussion");
    }
    QVERIFY(storage.listOutbox(scope, 0).entries.isEmpty());
    const auto sent = storage.queryImapMessages(scope.profileId, scope.bindingReceipt,
                                                1, {}, 50, 0, {}, u"sent", true);
    QCOMPARE(sent.messages.size(), 1);
    const auto &item = sent.messages.first();
    QVERIFY(!item.recipients.contains(draft.bcc));
    const auto stored = storage.readMessage(scope, item.sourceFolderId, item.messageId);
    QVERIFY(stored.ok());
    QCOMPARE(stored.source.nativeId, microsoft ? "immutable==" : "remote");
    QCOMPARE(item.threadId, microsoft ? "topic" : "discussion");
  }

private slots:
  void confirmedFastmailSend_data() {
    QTest::addColumn<QString>("fault");
    QTest::addColumn<QString>("state");
    QTest::newRow("confirmed") << QString{} << u"complete"_s;
    QTest::newRow("scheduled") << u"scheduled"_s << u"complete"_s;
    QTest::newRow("pre-checkpoint") << u"offline"_s << u"retryable"_s;
    QTest::newRow("lost-reply") << u"interrupted"_s << u"unknown"_s;
    QTest::newRow("unfiled") << u"filing"_s << u"accepted"_s;
    QTest::newRow("sent-offline") << u"sync"_s << u"accepted"_s;
    QTest::newRow("wrong-sent-copy") << u"mismatch"_s << u"accepted"_s;
    QTest::newRow("alias-removed") << u"replaced"_s << u"user-action"_s;
    QTest::newRow("rate-limited") << u"rateLimit"_s << u"retryable"_s;
    QTest::newRow("delivery-failure") << u"failure"_s << u"delivery-failed"_s;
  }

  void confirmedFastmailSend() {
    QFETCH(QString, fault);
    QFETCH(QString, state);
    namespace Lease = HyprShelld::EmailCredentialLease;
    const auto uuid = [] { return QUuid::createUuid().toString(QUuid::WithoutBraces); };
    QTemporaryDir temporary;
    bool failReturn = false;
    const bool scheduled = fault == u"scheduled";
    qint64 now = QDateTime::currentMSecsSinceEpoch();
    EmailStorage storage(temporary.filePath(u"mail"_s), [&](QStringView point) {
      return point == u"outbox-cancel-before-commit" && failReturn;
    }, [&] { return now; });
    const EmailProfileBinding profile{.profileId = uuid(), .accountId = uuid(),
        .serviceConnectionId = uuid(), .providerId = u"fastmail"_s,
        .displayName = u"Test"_s, .adapterKind = fastmail, .bindingReceipt = uuid(),
        .bindingGeneration = 1, .activationState = u"active"_s, .backgroundEnabled = scheduled};
    const ProfileScope scope{profile.profileId, profile.bindingReceipt, 1};
    FastmailFixture fixture;
    fixture.fault = fault;
    fixture.engine = true;
    const auto sender = HyprShelld::EmailIdentity::make(u"alias", fixture.message.sender);
    const LocalDraft draft{.draftId = uuid(), .to = fixture.message.recipients.at(0),
        .bcc = fixture.message.recipients.at(1), .subject = u"Confirmed"_s,
        .plainBody = u"Test body"_s,
        .attachments = QVector<DraftAttachment>{{uuid(), u"proof.txt"_s, "test"_ba}},
        .identityId = fixture.identityId, .identitySpecified = true};
    QVERIFY(storage.open().ok());
    QVERIFY(storage.reconcileProfile(profile).ok());
    QVERIFY(storage.replaceIdentities(scope, {*sender}, true).ok());
    QVERIFY(storage.saveDraft(scope, draft).ok());
    const auto key = storage.queueDraft(scope, {draft.draftId, 1}).entry.outboxId;
    QVERIFY(!key.isEmpty());

    auto engine = QDBusConnection::connectToBus(QDBusConnection::SessionBus, uuid());
    auto app = QDBusConnection::connectToBus(QDBusConnection::SessionBus, uuid());
    const auto disconnectBuses = qScopeGuard([&] {
      app.unregisterService(u"org.hyprshelld.EmailApp1"_s);
      engine.unregisterService(QString::fromLatin1(emailBusName));
      QDBusConnection::disconnectFromBus(engine.name());
      QDBusConnection::disconnectFromBus(app.name());
    });
    QVERIFY(app.registerService(u"org.hyprshelld.EmailApp1"_s));
    QVERIFY(engine.registerService(QString::fromLatin1(emailBusName)));
    const auto path = QString::fromLatin1(emailObjectPath);
    const QVariantList args{scope.profileId, scope.bindingReceipt, 1ULL, key};
    auto call = [&](const QString &name, QVariantList values) {
      auto request = QDBusMessage::createMethodCall(QString::fromLatin1(emailBusName), path,
                                                   QString::fromLatin1(emailBusName), name);
      request.setArguments(values);
      QDBusPendingCallWatcher pending(app.asyncCall(request, 5000));
      QEventLoop loop;
      connect(&pending, &QDBusPendingCallWatcher::finished, &loop, &QEventLoop::quit);
      if (!pending.isFinished())
        loop.exec();
      return pending.reply();
    };
    int leases = 0;
    auto lease = [&](Lease::Request request, int) {
      ++leases;
      EmailCredentialLeaseResult grant;
      grant.granted = request.role == u"api";
      grant.requestId = request.requestId;
      grant.profileId = request.profileId;
      grant.role = request.role;
      grant.bindingGeneration = request.bindingGeneration;
      grant.bindingReceipt = request.bindingReceipt;
      grant.endpoint = Lease::mailApiEndpoint(fastmail);
      grant.audience = Lease::canonicalEndpointAuthority(grant.endpoint, grant.role);
      grant.loginName = account;
      grant.secret = SecureLeaseBytes(token);
      grant.expiresAtUnixMs = QDateTime::currentMSecsSinceEpoch() + 120000;
      return grant;
    };
    auto run = [&](bool recovery) {
      ImapSyncCoordinator worker(storage, {
          .acquireLease = lease,
          .apiSync = [&](const QString &kind, const EmailCredentialLeaseResult &grant,
                         const ImapPageRequest &page, GCancellable *cancel) {
            return fixture.adapter().sync(kind, grant.secret.bytes(), page, cancel, grant.loginName);
          },
          .submissionAdapter = fixture.adapter()}, {});
      EmailEngineService service(storage, nullptr, [&](const QString &owner) {
        return owner == app.baseService();
      });
      service.setSyncRuntime([&](auto binding, auto target, auto done) {
        return worker.request(binding, std::move(done), target);
      }, [&](auto id) { worker.cancel(id); });
      QVERIFY(engine.registerObject(path, &service, QDBusConnection::ExportAllSlots));
      const auto unregister = qScopeGuard([&] { engine.unregisterObject(path); });
      auto review = [&] {
        const auto reply = call(u"ReviewOutbox"_s, args);
        return qdbus_cast<QVariantMap>(reply.arguments().value(0));
      };
      const auto send = u"SendOutbox"_s;
      const auto check = u"CheckSubmission"_s;
      const auto confirm = u"confirmation"_s;
      QDBusMessage reply;
      if (fault == u"offline") {
        QVERIFY(storage.beginSubmission(scope, key, true).ok());
        reply = call(check, args);
        QVERIFY(fixture.calls.isEmpty());
      } else if (recovery) {
        QVERIFY(review().isEmpty());
        QVERIFY(!storage.retryOutbox(scope, key).ok());
        if (fault == u"interrupted") {
          // A manually filed draft with no submission record proves nothing.
          fixture.filed = true;
          fixture.fault = "absent";
          const auto ambiguous = call(check, args);
          QCOMPARE(qdbus_cast<QVariantMap>(ambiguous.arguments().value(0))
                       .value(u"state"_s).toString(), u"unknown"_s);
          QVERIFY(!storage.retryOutbox(scope, key).ok());
        }
        fixture.fault.clear();
        reply = call(check, args);
      } else {
        const auto reviewed = review();
        QCOMPARE(reviewed.size(), 8);
        QCOMPARE(reviewed.value(u"identityAddress"_s), QVariant(sender->address));
        QCOMPARE(reviewed.value(u"bcc"_s), QVariant(draft.bcc));
        QCOMPARE(reviewed.value(u"attachmentCount"_s), QVariant(1U));
        auto wrong = args;
        wrong.last() = uuid();
        QCOMPARE(call(send, wrong + QVariantList{reviewed[confirm]}).type(), QDBusMessage::ErrorMessage);
        QCOMPARE(call(send, args + QVariantList{reviewed[confirm]}).type(), QDBusMessage::ErrorMessage);
        if (fault.isEmpty()) {
          const auto withdrawn = review()[confirm];
          QVERIFY(!withdrawn.toString().isEmpty());
          failReturn = true;
          QCOMPARE(call(u"CancelOutbox"_s, args).type(), QDBusMessage::ErrorMessage);
          failReturn = false;
          QCOMPARE(storage.listOutbox(scope, 0).entries.size(), 1);
          QCOMPARE(call(send, args + QVariantList{withdrawn}).errorName(),
                   u"org.hyprshelld.Email1.Error.InvalidRequest"_s);
          QCOMPARE(leases, 0);
        }
        const auto authorized = args + QVariantList{review()[confirm]};
        QVERIFY(fixture.calls.isEmpty());
        if (scheduled) {
          service.setSyncConditions({.online = true});
          const auto due = (now / 60000 + 60) * 60000;
          const auto schedule = authorized + QVariantList{QString{}, due, u"UTC"_s};
          const auto saved = call(u"ScheduleOutbox"_s, schedule);
          QCOMPARE(saved.type(), QDBusMessage::ReplyMessage);
          QVERIFY(saved.arguments().value(0).toBool());
          QCOMPARE(call(u"ScheduleOutbox"_s, schedule).type(), QDBusMessage::ErrorMessage);
          QCOMPARE(call(send, authorized).type(), QDBusMessage::ErrorMessage);
          QCOMPARE(leases, 0);
          QVERIFY(fixture.calls.isEmpty());
          QSignalSpy delivery(&service, &EmailEngineService::OutboxChanged);
          now = due;
          emit service.SnapshotChanged(storage.snapshot().revision);
          emit service.SnapshotChanged(storage.snapshot().revision);
          QTRY_COMPARE_WITH_TIMEOUT(delivery.size(), 2, 15000);
          return;
        }
        reply = call(send, authorized);
        QCOMPARE(call(send, authorized).type(), QDBusMessage::ErrorMessage);
      }
      QVERIFY2(reply.type() == QDBusMessage::ReplyMessage, qPrintable(reply.errorMessage()));
      const auto result = qdbus_cast<QVariantMap>(reply.arguments().value(0));
      QCOMPARE(result.size(), 2);
      QCOMPARE(result.value(u"outboxId"_s), QVariant(key));
      QCOMPARE(result.value(u"state"_s).toString(), recovery ? u"complete"_s : state);
    };
    run(false);
    QVERIFY(fixture.valid);
    if (state == u"accepted" || state == u"unknown") {
      storage.close();
      QVERIFY(storage.open().ok());
      const auto list = storage.listOutbox(scope, 0);
      QCOMPARE(list.entries.size(), 1);
      QVERIFY(list.entries.first().canCheck && !list.entries.first().canSend);
      run(true);
    }
    QVERIFY(fixture.valid);
    if (state == u"complete" || state == u"unknown" || state == u"accepted") {
      const auto list = storage.listOutbox(scope, 0);
      QVERIFY(list.ok() && list.entries.isEmpty());
      const auto sent = storage.queryImapMessages(scope.profileId, scope.bindingReceipt,
                                                  1, {}, 50, 0, {}, u"sent", true);
      QCOMPARE(sent.messages.size(), 1);
      const auto &item = sent.messages.first();
      const auto stored = storage.readMessage(scope, item.sourceFolderId, item.messageId);
      QVERIFY(stored.ok());
      QCOMPARE(stored.source.nativeId, fixture.emailId);
      QCOMPARE(item.threadId, "submission-topic");
      QVERIFY(!sent.messages.first().recipients.contains(draft.bcc));
    }
    if (fault == u"offline")
      QCOMPARE(leases, 0);
    QCOMPARE(fixture.calls.count("EmailSubmission/set"),
             fault == u"replaced" || fault == u"offline" ? 0 : 1);
  }

  void fastmailSubmission_data() {
    QTest::addColumn<QString>("fault");
    QTest::addColumn<int>("outcome");
    QTest::addColumn<bool>("uploaded");
    QTest::addColumn<bool>("submitted");
    const auto row = [](const char *fault, SubmissionOutcome outcome,
                        bool uploaded, bool submitted) {
      QTest::newRow(fault) << QString::fromLatin1(fault) << int(outcome)
                           << uploaded << submitted;
    };
    using enum SubmissionOutcome;
    row("success", Accepted, true, true);
    row("account", TemporaryFailure, false, false);
    row("readonly", TemporaryFailure, false, false);
    row("denied", TemporaryFailure, false, false);
    row("api", TemporaryFailure, false, false);
    row("origin", Rejected, false, false);
    row("replaced", Rejected, false, false);
    row("reassigned", Rejected, false, false);
    row("disabled", Rejected, false, false);
    row("redirect", TemporaryFailure, true, false);
    row("size", TemporaryFailure, true, false);
    row("changed", Rejected, true, false);
    row("checkpoint", TemporaryFailure, true, false);
    row("interrupted", Unknown, true, true);
    row("wrongResponse", Unknown, true, true);
    row("rateLimit", TemporaryFailure, true, true);
    row("invalidRecipients", Rejected, true, true);
    row("filing", Accepted, true, true);
    row("method-serverUnavailable", TemporaryFailure, true, true);
    row("method-rateLimit", TemporaryFailure, true, true);
    row("method-forbidden", Rejected, true, true);
    row("method-serverPartialFail", Unknown, true, true);
    row("method-uncorrelated", Unknown, true, true);
    row("method-serverFail", Unknown, true, true); // Contradictory responses
  }

  void fastmailSubmission() {
    QFETCH(QString, fault);
    QFETCH(int, outcome);
    QFETCH(bool, uploaded);
    QFETCH(bool, submitted);
    FastmailFixture fixture;
    fixture.fault = fault;
    const auto result = fixture.submit();
    QVERIFY(fixture.valid);
    QCOMPARE(int(result.outcome), outcome);
    QCOMPARE(result.filed, fault == u"success");
    QCOMPARE(fixture.calls.count("upload"), int(uploaded));
    QCOMPARE(fixture.calls.count("EmailSubmission/set"), int(submitted));
    QCOMPARE(fixture.calls.count("checkpoint"),
             int(submitted || fault == u"checkpoint"));
  }

  void fastmailDuplicateImportMustBeTheExactUnsentDraft() {
    for (const auto &fault :
         {"absent"_L1, "changed"_L1, "mismatch"_L1, "submitted"_L1}) {
      FastmailFixture fixture;
      fixture.duplicate = true;
      fixture.fault = fault;
      const auto result = fixture.submit();
      QVERIFY(fixture.valid);
      const auto allowed = fault == u"absent";
      QCOMPARE(result.outcome, allowed ? SubmissionOutcome::Accepted
                                       : SubmissionOutcome::Rejected);
      QCOMPARE(fixture.calls.count("EmailSubmission/set"), int(allowed));
    }
  }

  void fastmailRecoveryNeverResubmits() {
    FastmailFixture fixture;
    fixture.fault = "interrupted";
    QCOMPARE(fixture.submit().outcome, SubmissionOutcome::Unknown);
    fixture.fault = "absent";
    QCOMPARE(fixture.check().outcome, SubmissionOutcome::Unknown);
    fixture.fault = "mismatch";
    QCOMPARE(fixture.check().outcome, SubmissionOutcome::Unknown);
    fixture.fault = "wrongSubmission";
    QCOMPARE(fixture.check().outcome, SubmissionOutcome::Unknown);
    fixture.fault = "canceled";
    QVERIFY(fixture.check().deliveryFailed);
    fixture.fault = "mixed";
    QVERIFY(!fixture.check().filed);
    QVERIFY(!fixture.calls.contains("Email/set"));
    fixture.fault.clear();
    const auto repaired = fixture.check();
    QCOMPARE(repaired.outcome, SubmissionOutcome::Accepted);
    QVERIFY(repaired.filed);
    QVERIFY(!repaired.deliveryFailed);
    fixture.filed = true;
    fixture.fault = "absent";
    QCOMPARE(fixture.check().outcome, SubmissionOutcome::Accepted);
    fixture.fault = "failure";
    QVERIFY(fixture.check().deliveryFailed);
    QVERIFY(fixture.valid);
    QCOMPARE(fixture.calls.count("Email/set"), 1);
    QCOMPARE(fixture.calls.count("upload"), 1);
    QCOMPARE(fixture.calls.count("Email/import"), 1);
    QCOMPARE(fixture.calls.count("EmailSubmission/set"), 1);
  }

  void fastmailTargetsAnOlderSentMessageWithoutChangingThePageAnchor() {
    Fixture fixture;
    const auto adapter = fixture.adapter("api.fastmail.com");
    ImapPageRequest request;
    request.role = "sent";
    request.maximumMessages = 2;
    request.sentEmailId = "older";
    const auto page = adapter.sync(fastmail, token, request, nullptr, account);
    QCOMPARE(page.status, Status::Ready);
    QCOMPARE(page.nextPageToken, "mail1");
    QCOMPARE(page.messages.size(), 1);
    QCOMPARE(page.messages.first().nativeId, "older");
    QCOMPARE(fixture.methods.at(1).at(1)[u"limit"].toInt(), 1);
    QCOMPARE(fixture.methods.last().at(1)[u"ids"].toArray(),
             (QJsonArray{"mail1", "older"}));
    QVERIFY(fixture.validRequests);
    request.pageToken = "mail1";
    QCOMPARE(adapter.sync(fastmail, token, request, nullptr, account).status,
             Status::Invalid);
    request.pageToken.clear();
    request.role = "inbox";
    QCOMPARE(adapter.sync(fastmail, token, request, nullptr, account).status,
             Status::Invalid);
  }

  void gmailSubmitsOnlyTheVerifiedAliasAndExactParent() {
    GmailFixture fixture;
    const auto result = fixture.submit();
    QCOMPARE(result.outcome, SubmissionOutcome::Accepted);
    QCOMPARE(result.emailId, "remote");
    QVERIFY(fixture.profile.validRequests);
    QCOMPARE(fixture.calls, QStringList({"sendAs", "findParent", "parent",
                                         "checkpoint", "send"}));
    QCOMPARE(fixture.posted.size(), 2);
    QCOMPARE(fixture.posted["threadId"].toString(), "discussion");
    const auto raw = fixture.posted["raw"].toString().toLatin1();
    const auto mime =
        QByteArray::fromBase64(raw, QByteArray::Base64UrlEncoding);
    QCOMPARE(mime, privateSubmissionMime(fixture.message).value());
    QVERIFY(mime.contains("\r\nFrom: work@example.test\r\n"));
    QVERIFY(mime.contains("\r\nBcc: hidden@example.test\r\n"));
    QVERIFY(mime.contains("\r\nIn-Reply-To: <parent+id@example.test>\r\n"));
    QVERIFY(mime.contains("\r\nReferences: <parent+id@example.test>\r\n"));
    QVERIFY(!fixture.message.mime.contains("hidden@example.test"));
    QVERIFY(!raw.contains('/') && !raw.contains('+') && !raw.contains('='));
  }

  void gmailUploadWindowGrowsWithWireSize() {
    GmailFixture small;
    QCOMPARE(small.submit().outcome, SubmissionOutcome::Accepted);
    GmailFixture large;
    large.message.mime += (QByteArray(510, 'x') + "\r\n").repeated(16384);
    large.response = {};
    QCOMPARE(large.submit().outcome, SubmissionOutcome::Unknown);
    QVERIFY(large.submissionTimeoutMs > small.submissionTimeoutMs);
    QVERIFY(large.submissionTimeoutMs > 60000);
    QVERIFY(large.submissionTimeoutMs <= 600000);
    QCOMPARE(large.calls.count("send"), 1);
  }

  void gmailDoesNotGuessAConversation() {
    for (const auto &fault : {"mismatch", "duplicate", "thread", "several",
                              "more", "absent", "draft", "subject"}) {
      GmailFixture fixture(QString::fromLatin1(fault) == "subject"
                               ? u"Re: New topic"_s
                               : u"Re: Workshop"_s);
      fixture.fault = fault;
      QCOMPARE(fixture.submit().outcome, SubmissionOutcome::Accepted);
      QVERIFY(!fixture.posted.contains("threadId"));
      QVERIFY(fixture.profile.validRequests);
      QCOMPARE(fixture.calls.count("send"), 1);
    }
    for (const auto &parent : {QString{}, u"<unsafe&query@example.test>"_s}) {
      GmailFixture fixture(u"Fwd: Workshop"_s, parent);
      QCOMPARE(fixture.submit().outcome, SubmissionOutcome::Accepted);
      QCOMPARE(fixture.calls, QStringList({"sendAs", "checkpoint", "send"}));
      QVERIFY(!fixture.posted.contains("threadId"));
    }
  }

  void gmailPreflightFailureNeverSubmits() {
    GmailFixture conflict;
    conflict.profile.identities.append(
        QJsonObject{{"sendAsEmail", "WORK@example.test"},
                    {"verificationStatus", "pending"}});
    QCOMPARE(conflict.submit().outcome, SubmissionOutcome::TemporaryFailure);
    QCOMPARE(conflict.calls, QStringList{"sendAs"});

    GmailFixture fixture;
    fixture.profile.identities[1] =
        QJsonObject{{"sendAsEmail", fixture.message.sender},
                    {"verificationStatus", "pending"}};
    QCOMPARE(fixture.submit().outcome, SubmissionOutcome::Rejected);
    fixture.profile.identities.removeLast();
    QCOMPARE(fixture.submit().outcome, SubmissionOutcome::Rejected);
    fixture.profile.identityStatus = 401;
    QCOMPARE(fixture.submit().outcome, SubmissionOutcome::TemporaryFailure);
    fixture.identityId =
        HyprShelld::EmailIdentity::make(u"gmail", u"me@example.test"_s)->id;
    QCOMPARE(fixture.submit().outcome, SubmissionOutcome::Rejected);
    QCOMPARE(fixture.calls, QStringList({"sendAs", "sendAs", "sendAs"}));
    QVERIFY(fixture.profile.validRequests);
    GmailFixture reply;
    reply.fault = "offline";
    QCOMPARE(reply.submit().outcome, SubmissionOutcome::TemporaryFailure);
    QVERIFY(!reply.calls.contains("checkpoint"));
    reply.fault = "checkpoint";
    QCOMPARE(reply.submit().outcome, SubmissionOutcome::TemporaryFailure);
    QCOMPARE(reply.calls.count("checkpoint"), 1);
    QVERIFY(!reply.calls.contains("send"));
  }

  void gmailResponseNeverTriggersASecondPost() {
    using Outcome = SubmissionOutcome;
    const QList<std::pair<Reply, Outcome>> responses{
        {{400, {}}, Outcome::Rejected},
        {{401, {}}, Outcome::TemporaryFailure},
        {{403, {}}, Outcome::Rejected},
        {{403, R"({"error":{"errors":[{"reason":"userRateLimitExceeded"}]}})"},
         Outcome::TemporaryFailure},
        {{429, {}}, Outcome::TemporaryFailure},
        {{0, {}}, Outcome::Unknown},
        {{307, {}}, Outcome::Unknown},
        {{408, {}}, Outcome::Unknown},
        {{503, {}}, Outcome::Unknown},
        {{200, "malformed"}, Outcome::Unknown},
        {json({{"id", "../bad"}}), Outcome::Unknown},
        {json({{"id", "remote"}, {"error", "bad"}}), Outcome::Unknown},
        {json({{"id", "remote"}, {"labelIds", QJsonArray{"DRAFT"}}}),
         Outcome::Unknown}};
    for (const auto &[reply, expected] : responses) {
      GmailFixture fixture(u"Workshop"_s, {});
      fixture.response = reply;
      const auto result = fixture.submit();
      QCOMPARE(result.outcome, expected);
      QVERIFY(result.emailId.isEmpty());
      QCOMPARE(fixture.calls, QStringList({"sendAs", "checkpoint", "send"}));
      QVERIFY(fixture.profile.validRequests);
    }
  }

  void gmailAmbiguousReplyAcknowledgementNeedsVerification() {
    for (const auto &response :
         {json({{"id", "parent"}}),
          json({{"id", "remote"}, {"threadId", "different"}})}) {
      GmailFixture fixture;
      fixture.response = response;
      QCOMPARE(fixture.submit().outcome, SubmissionOutcome::Unknown);
      QCOMPARE(fixture.calls.count("send"), 1);
      QCOMPARE(fixture.check().outcome, SubmissionOutcome::Accepted);
      QCOMPARE(fixture.calls.count("send"), 1);
    }
  }

  void gmailRecoveryRequiresAnExactSentCopy() {
    GmailFixture fixture;
    fixture.response = {};
    QCOMPARE(fixture.submit().outcome, SubmissionOutcome::Unknown);
    for (const auto &fault :
         {"absent", "offline", "several", "more", "duplicate", "thread",
          "mismatch", "sender", "wrongFolder", "draft"}) {
      fixture.fault = fault;
      QCOMPARE(fixture.check().outcome, SubmissionOutcome::Unknown);
    }
    fixture.fault.clear();
    const auto found = fixture.check();
    QCOMPARE(found.outcome, SubmissionOutcome::Accepted);
    QCOMPARE(found.emailId, "remote");
    QCOMPARE(fixture.calls.count("send"), 1);
    QCOMPARE(fixture.calls.count("checkpoint"), 1);
    fixture.calls.clear();
    QCOMPARE(fixture.check("../bad").outcome, SubmissionOutcome::Unknown);
    QCOMPARE(fixture.check(found.emailId).outcome, SubmissionOutcome::Accepted);
    QCOMPARE(fixture.calls, QStringList{"sent"});
    QVERIFY(fixture.profile.validRequests);
  }

  void gmailTargetsAnOlderSentMessageWithoutChangingThePageToken() {
    GmailFixture fixture;
    const auto adapter = fixture.adapter();
    ImapPageRequest request;
    request.role = "sent";
    request.maximumMessages = 2;
    request.sentEmailId = "remote";
    const auto page = adapter.sync(gmail, token, request);
    QCOMPARE(page.status, Status::Ready);
    QCOMPARE(page.nextPageToken, "abc+/=");
    QCOMPARE(fixture.pageSize, 1);
    QCOMPARE(page.messages.size(), 1);
    const auto &sent = page.messages.first();
    QCOMPARE(sent.nativeId, request.sentEmailId);
    QCOMPARE(sent.rfcMessageId, fixture.message.messageId);
    QCOMPARE(sent.recipients, QStringList{fixture.draft.to});
    QVERIFY(fixture.profile.validRequests);
    request.pageToken = page.nextPageToken;
    QCOMPARE(adapter.sync(gmail, token, request).status, Status::Invalid);
    request.pageToken.clear();
    request.role = "inbox";
    QCOMPARE(adapter.sync(gmail, token, request).status, Status::Invalid);
  }

  void gmailListsOnlyPrimaryAndVerifiedSenders() {
    Fixture fixture;
    const auto adapter = fixture.adapter("gmail.googleapis.com");
    const QJsonObject primary{{"sendAsEmail", "me@example.test"},
                              {"displayName", "Avery"},
                              {"isPrimary", true}};
    const QJsonObject alias{{"sendAsEmail", "work@example.test"},
                            {"displayName", "Studio"},
                            {"isDefault", true},
                            {"verificationStatus", "accepted"},
                            {"signature", "<b>private</b>"},
                            {"replyToAddress", "untrusted@example.test"}};
    fixture.identities = {
        primary,
        alias,
        QJsonObject{{"sendAsEmail", "WORK@example.test"},
                    {"verificationStatus", "accepted"}},
        QJsonObject{{"sendAsEmail", "pending@example.test"},
                    {"verificationStatus", "pending"}},
        QJsonObject{{"sendAsEmail", "unknown@example.test"}},
        QJsonObject{
            {"sendAsEmail", "bad@example.test\nBcc: hidden@example.test"},
            {"verificationStatus", "accepted"}}};
    ImapPageRequest request;
    request.role = "inbox";
    request.discoverIdentities = true;
    const auto result = adapter.sync(gmail, token, request);
    QCOMPARE(result.status, Status::Ready);
    QVERIFY(result.identities);
    const auto &entries = *result.identities;
    QCOMPARE(entries.size(), 2);
    QCOMPARE(entries.first().address, "me@example.test");
    QCOMPARE(entries.first().name, "Avery");
    QVERIFY(!entries.first().preferred);
    QCOMPARE(entries.last().address, "work@example.test");
    QCOMPARE(entries.last().name, "Studio");
    QVERIFY(entries.last().preferred);
    QVERIFY(!QUuid(entries.last().id).isNull());
    const auto id = entries.last().id;
    fixture.identities = {primary,
                          QJsonObject{{"sendAsEmail", "WORK@example.test"},
                                      {"verificationStatus", "accepted"},
                                      {"displayName", "New name"}},
                          QJsonObject{{"sendAsEmail", "pending@example.test"},
                                      {"verificationStatus", "pending"},
                                      {"isDefault", true}}};
    const auto changed = adapter.sync(gmail, token, request);
    QVERIFY(changed.identities && changed.identities->size() == 2);
    QVERIFY(changed.identities->first().preferred);
    QCOMPARE(changed.identities->last().id, id);
    QCOMPARE(changed.identities->last().name, "New name");
    request.pageToken = result.nextPageToken;
    QVERIFY(!adapter.sync(gmail, token, request).identities);
    auto read = bodyRequest(result);
    read.discoverIdentities = true;
    fixture.readMessage =
        QJsonObject{{"id", "abc"},
                    {"labelIds", QJsonArray{"INBOX"}},
                    {"payload", QJsonObject{{"mimeType", "text/plain"},
                                            {"body", dataPart("Hi")}}}};
    const auto opened = adapter.sync(gmail, token, read);
    QCOMPARE(opened.status, Status::Ready);
    QVERIFY(!opened.identities);
    QCOMPARE(fixture.identityLookups, 2);
    QVERIFY(fixture.validRequests);
  }

  void fastmailBindsConcreteSendersToSubmissionAccount() {
    Fixture fixture;
    const auto adapter = fixture.adapter("api.fastmail.com");
    const QJsonObject main{
        {"id", "identity-A"}, {"email", "me@example.test"}, {"name", "Avery"}};
    const QJsonObject first{
        {"id", "identity-B"},
        {"email", "work@example.test"},
        {"name", "Studio"},
        {"htmlSignature", "ignored"},
        {"bcc", QJsonArray{QJsonObject{{"email", "hidden@example.test"}}}}};
    const QJsonObject other{{"id", "identity-C"},
                            {"email", "WORK@example.test"}};
    fixture.identities = {
        first,
        main,
        other,
        QJsonObject{{"id", "wildcard"}, {"email", "*@example.test"}},
        QJsonObject{{"email", "missing-id@example.test"}},
        QJsonObject{{"id", "disabled"},
                    {"email", "disabled@example.test"},
                    {"isEnabled", false}},
        QJsonObject{{"id", "pending"},
                    {"email", "unverified@example.test"},
                    {"isVerified", false}}};
    ImapPageRequest request;
    request.discoverIdentities = true;
    request.folderServerIdentity = "alias";
    const auto sync = [&] {
      return adapter.sync(fastmail, token, request, nullptr, account);
    };
    const auto initial = sync();
    QCOMPARE(initial.status, Status::Ready);
    QVERIFY(initial.identities && initial.identities->size() == 2);
    const auto &alias = initial.identities->first();
    QCOMPARE(alias.address.toLower(), "work@example.test");
    QVERIFY(!alias.preferred && !QUuid(alias.id).isNull());
    QVERIFY(initial.identities->last().preferred);
    QCOMPARE(initial.identities->last().address, "me@example.test");
    fixture.identities = {other, first, main};
    QCOMPARE(sync().identities, initial.identities);
    fixture.identities = {main, QJsonObject{{"id", "identity-A"},
                                            {"email", "other@example.test"}}};
    QVERIFY(!sync().identities);
    fixture.identities = {};
    const auto empty = sync();
    QVERIFY(empty.identities && empty.identities->isEmpty());
    fixture.identities = {main};
    fixture.wrongIdentityAccount = true;
    const auto wrong = sync();
    QCOMPARE(wrong.status, Status::Ready);
    QVERIFY(!wrong.identities);
    fixture.wrongIdentityAccount = false;
    fixture.readOnly = true;
    QVERIFY(!sync().identities);
    fixture.readOnly = false;
    fixture.primarySubmission = "other";
    QVERIFY(!sync().identities);
    fixture.primarySubmission = account;
    fixture.submissionAvailable = false;
    QVERIFY(!sync().identities);
    fixture.submissionAvailable = true;
    request.inventoryOnly = true;
    QVERIFY(!sync().identities);
    QCOMPARE(fixture.identityLookups, 5);
    request.inventoryOnly = false;
    const QJsonObject billing{{"id", "billing"}, {"email", "billing@example.test"}};
    fixture.identities = {first, billing};
    const auto alphabetical = sync();
    QVERIFY(alphabetical.identities && alphabetical.identities->size() == 2);
    QCOMPARE(alphabetical.identities->first().address, "billing@example.test");
    fixture.identities = {billing, first};
    QCOMPARE(sync().identities, alphabetical.identities);
    QVERIFY(fixture.validRequests);
  }

  void optionalIdentityErrorsPreserveMailAndRespectCancellation() {
    Fixture fixture;
    const auto adapter = fixture.adapter("gmail.googleapis.com");
    ImapPageRequest request;
    request.discoverIdentities = true;
    const QJsonObject primary{{"isPrimary", true},
                              {"sendAsEmail", "me@example.test"}};
    fixture.identities = {primary};
    for (const auto status : {302, 403, 429, 503}) {
      fixture.identityStatus = status;
      const auto result = adapter.sync(gmail, token, request);
      QCOMPARE(result.status, Status::Ready);
      QCOMPARE(result.messages.size(), 1);
      QVERIFY(!result.identities);
      QVERIFY(!result.diagnosticCode.contains("private"));
    }
    fixture.identityStatus = 200;
    fixture.identities.append(QJsonObject{
        {"isPrimary", true}, {"sendAsEmail", "second@example.test"}});
    QVERIFY(!adapter.sync(gmail, token, request).identities);
    fixture.identities = {primary};
    for (int i = 1; i <= 100; ++i)
      fixture.identities.append(
          QJsonObject{{"verificationStatus", "accepted"},
                      {"sendAsEmail", u"alias%1@example.test"_s.arg(i)}});
    const auto oversized = adapter.sync(gmail, token, request);
    QCOMPARE(oversized.status, Status::Ready);
    QVERIFY(!oversized.identities);
    fixture.identities.removeLast();
    const auto bounded = adapter.sync(gmail, token, request);
    QVERIFY(bounded.identities && bounded.identities->size() == 100);
    fixture.cancelIdentity = g_cancellable_new();
    const auto stopped =
        adapter.sync(gmail, token, request, fixture.cancelIdentity);
    g_clear_object(&fixture.cancelIdentity);
    QCOMPARE(stopped.status, Status::Cancelled);
    QVERIFY(!stopped.identities && stopped.messages.isEmpty());
    QVERIFY(fixture.validRequests);
  }

  void allGmailLabelsAndHeaderOnlyPaging() {
    Fixture fixture;
    const auto adapter = fixture.adapter("gmail.googleapis.com");
    ImapPageRequest request;
    request.role = "inbox";
    const auto result = adapter.sync(gmail, token, request);
    QCOMPARE(result.status, Status::Ready);
    QCOMPARE(result.folders.size(), 5);
    QCOMPARE(result.folders.last().specialUse, Role::Archive);
    QCOMPARE(result.messages.size(), 1);
    QVERIFY(result.selectedFolder);
    QCOMPARE(result.selectedFolder->serverIdentity, "INBOX");
    const auto message = result.messages.first();
    QCOMPARE(message.nativeId, "abc");
    QCOMPARE(message.threadId, fixture.thread.toString());
    QCOMPARE(message.sender, "Team <news@example.test>");
    QCOMPARE(message.to, QStringList{"work@example.test"});
    QCOMPARE(message.cc, QStringList{"friend@example.test"});
    QCOMPARE(message.replyTo, QStringList({"\"Smith, Jo\" <jo@example.test>",
                                           "help@example.test"}));
    QCOMPARE(message.rfcMessageId, "<id@example.test>");
    QCOMPARE(message.references, QStringList{"<parent@example.test>"});
    QCOMPARE(message.subject, QString::fromUtf8("Email ✓"));
    QCOMPARE(message.internalDateUtcMs, qint64(1700000000000));
    QVERIFY(message.systemFlags & ImapMessageFlagged);
    QVERIFY(!(message.systemFlags & ImapMessageSeen));
    QCOMPARE(message.recipients,
             QStringList({"work@example.test", "friend@example.test"}));
    request.pageToken = result.nextPageToken;
    QCOMPARE(request.pageToken, "abc+/=");
    const auto old = adapter.sync(gmail, token, request);
    QCOMPARE(old.status, Status::Ready);
    QVERIFY(old.pageComplete);
    QVERIFY(fixture.urls.last().toEncoded().contains("pageToken=abc%2B%2F%3D"));
    request.pageToken.clear();
    request.role.clear();
    request.folderServerIdentity = "Label_7";
    const auto alias = adapter.sync(gmail, token, request);
    QCOMPARE(alias.status, Status::Ready);
    QCOMPARE(alias.messages.size(), 1);
    QCOMPARE(alias.messages.first().uid, message.uid);
    request.role = "trash";
    QCOMPARE(adapter.sync(gmail, token, request).status, Status::Ready);
    QCOMPARE(QUrlQuery(fixture.urls.at(fixture.urls.size() - 2))
                 .queryItemValue("includeSpamTrash"),
             "true");
    QVERIFY(fixture.validRequests);
  }

  void fastmailNestedAliasAndPaging() {
    Fixture fixture;
    const auto adapter = fixture.adapter("api.fastmail.com");
    ImapPageRequest request;
    request.folderServerIdentity = "alias";
    const auto first = adapter.sync(fastmail, token, request, nullptr, account);
    QCOMPARE(first.status, Status::Ready);
    QCOMPARE(first.folders.size(), 5);
    QVERIFY(first.selectedFolder);
    QCOMPARE(first.selectedFolder->displayName, "Aliases/work@example.test");
    QVERIFY(!first.selectedFolder->subscribed);
    QCOMPARE(first.selectedFolder->totalMessages.value_or(0), quint64(2));
    QCOMPARE(first.messages.size(), 1);
    QCOMPARE(first.messages.first().sender, "Person <person@example.test>");
    QCOMPARE(first.messages.first().nativeId, "mail1");
    QCOMPARE(first.messages.first().threadId, fixture.thread.toString());
    QCOMPARE(first.messages.first().to, QStringList{"work@example.test"});
    QCOMPARE(first.messages.first().cc, QStringList{"friend@example.test"});
    QCOMPARE(
        first.messages.first().replyTo,
        QStringList{"\"A, \\\"Jo\\\" <a@example.test>\" <jo@example.test>"});
    QCOMPARE(first.messages.first().rfcMessageId, "id@example.test");
    QCOMPARE(first.messages.first().references,
             QStringList({"<first@example.test>", "<parent@example.test>"}));
    QCOMPARE(first.messages.first().recipients,
             QStringList({"work@example.test", "friend@example.test"}));
    QVERIFY(first.messages.first().systemFlags & ImapMessageSeen);
    QVERIFY(first.messages.first().systemFlags & ImapMessageFlagged);
    QCOMPARE(fixture.methods.at(1).at(1)[u"filter"][u"inMailbox"].toString(),
             "alias");
    request.pageToken = first.nextPageToken;
    QCOMPARE(request.pageToken, "mail1");
    const auto second =
        adapter.sync(fastmail, token, request, nullptr, account);
    QCOMPARE(second.status, Status::Ready);
    QCOMPARE(second.messages.size(), 1);
    QVERIFY(second.messages.first().uid != first.messages.first().uid);
    QVERIFY(second.pageComplete);
    QCOMPARE(fixture.methods.at(4).at(1)[u"anchor"].toString(), "mail1");
    QCOMPARE(fixture.methods.at(4).at(1)[u"anchorOffset"].toInt(), 1);
    QVERIFY(fixture.validRequests);
  }

  void fastmailInventoryAndMissingFolder() {
    Fixture fixture;
    const auto adapter = fixture.adapter("api.fastmail.com");
    ImapPageRequest request;
    request.inventoryOnly = true;
    const auto inventory =
        adapter.sync(fastmail, token, request, nullptr, account);
    QCOMPARE(inventory.status, Status::Ready);
    QVERIFY(!inventory.selectedFolder);
    QCOMPARE(fixture.methods.size(), 1);
    QCOMPARE(inventory.folders.at(2).specialUse, Role::Sent);
    QCOMPARE(inventory.folders.at(3).specialUse, Role::Trash);
    fixture.missing = true;
    request.inventoryOnly = false;
    request.folderServerIdentity = "alias";
    const auto result =
        adapter.sync(fastmail, token, request, nullptr, account);
    QCOMPARE(result.status, Status::FolderUnavailable);
    QCOMPARE(result.folders.size(), 4);
    QVERIFY(!result.selectedFolder);
    QCOMPARE(fixture.methods.size(), 2);
    QVERIFY(fixture.validRequests);
  }


  void graphDiscoversOnlyTheMailboxAddress() {
    ImapPageRequest page;
    page.role = "inbox";
    page.discoverIdentities = true;
    Fixture fixture;
    auto result = fixture.adapter("graph.microsoft.com").sync(graph, token, page);
    QVERIFY(fixture.validRequests);
    QCOMPARE(fixture.identityLookups, 1);
    QCOMPARE(result.status, Status::Ready);
    QVERIFY(result.identities && result.identities->size() == 1);
    const auto primary = HyprShelld::EmailIdentity::make(u"graph-user", u"work@example.test");
    QCOMPARE(result.identities->first().id, primary->id);
    QVERIFY(result.identities->first().preferred);
    for (int status : {200, 403, 503}) {
      ApiMailAdapter adapter([&](const auto &request, const auto &) {
        if (request.url().path() != u"/v1.0/me")
          return fixture.microsoft(request.url());
        auto response = json({{"id", "graph-user"}, {"mail", QJsonValue::Null},
                              {"userPrincipalName", "login@example.test"},
                              {"proxyAddresses", QJsonArray{"smtp:alias@example.test"}}});
        response.status = status;
        return response;
      });
      result = adapter.sync(graph, token, page);
      QCOMPARE(result.status, Status::Ready);
      QVERIFY(!result.messages.isEmpty());
      QVERIFY(!result.identities || result.identities->isEmpty());
    }
  }

  void graphChecksDraftBeforeSend_data() {
    QTest::addColumn<QString>("fault");
    QTest::addColumn<int>("status");
    QTest::addColumn<int>("expected");
    using Outcome = SubmissionOutcome;
    for (const auto *fault : {"wrong-account", "changed", "private-to-visible", "missing-blind",
                              "sender", "attachment-missing", "wrong-conversation", "path"})
      QTest::newRow(fault) << QString::fromLatin1(fault) << 0 << int(Outcome::Rejected);
    QTest::newRow("offline") << u"offline"_s << 0 << int(Outcome::TemporaryFailure);
    QTest::newRow("checkpoint") << u"checkpoint"_s << 0 << int(Outcome::TemporaryFailure);
    for (int status : {202, 302, 400, 401, 403, 404, 408, 429, 500, 503}) {
      const auto outcome = status == 202 ? Outcome::Accepted
          : status == 400 || status == 403 ? Outcome::Rejected
          : status == 401 || status == 429 ? Outcome::TemporaryFailure : Outcome::Unknown;
      QTest::newRow(qPrintable(QString::number(status))) << QString{} << status << int(outcome);
    }
  }

  void graphChecksDraftBeforeSend() {
    QFETCH(QString, fault);
    QFETCH(int, status);
    QFETCH(int, expected);
    GraphFixture fixture;
    auto &draft = fixture.draft;
    draft.attachmentCount = 1;
    draft.attachments = QVector<DraftAttachment>{{"id", "proof.txt", "test"_ba}};
    const auto message = prepareMessage(draft, QUuid::createUuid().toString(QUuid::WithoutBraces),
                                        1700000000000);
    QVERIFY(message);
    const auto sender = HyprShelld::EmailIdentity::make(u"graph-user", draft.identityAddress);
    fixture.response = {status, {}};
    ApiMailAdapter adapter([&](const auto &request, const auto &body) {
      const auto path = request.url().path();
      auto reply = fixture.respond(request, body);
      auto value = QJsonDocument::fromJson(reply.body).object();
      if (path == u"/v1.0/me" && fault == "wrong-account")
        value["id"] = "different-user";
      if (path.endsWith(u"/createReply") && fault == "path")
        value["id"] = "../send";
      if (path.endsWith(u"/immutable==")) {
        if (fault == "offline")
          return Reply{503, {}};
        if (fault == "changed")
          value["changeKey"] = "v2";
        if (fault == "sender")
          value.remove("from");
        if (fault == "attachment-missing")
          value["hasAttachments"] = false;
        if (fault == "private-to-visible")
          value["ccRecipients"] = value.value("bccRecipients");
        if (fault == "missing-blind")
          value.remove("bccRecipients");
        if (fault == "wrong-conversation")
          value["conversationId"] = "unrelated";
      }
      if (!value.isEmpty())
        reply.body = json(value).body;
      return reply;
    });
    const auto result = adapter.submitGraph(token, *message, sender->id, [&](const QString &id) {
      fixture.calls.append("checkpoint");
      return id == "immutable==" && fault != "checkpoint";
    });
    QCOMPARE(int(result), expected);
    QVERIFY(fixture.profile.validRequests);
    QCOMPARE(fixture.calls.count("send"), status ? 1 : 0);
    QCOMPARE(fixture.calls.count("checkpoint"), status || fault == "checkpoint" ? 1 : 0);
    if (status)
      QCOMPARE(fixture.calls.last(2), QStringList({"checkpoint", "send"}));
    if (fault == "wrong-account")
      QCOMPARE(fixture.calls, QStringList{"me"});
  }

  void graphPrivateMessageAndUpload_data() {
    QTest::addColumn<QString>("scenario");
    for (const auto *name : {"new", "ambiguous-parent", "changed-subject", "large",
                             "external-upload", "bad-range", "expired-upload"})
      QTest::newRow(name) << QString::fromLatin1(name);
  }

  void graphPrivateMessageAndUpload() {
    QFETCH(QString, scenario);
    const bool reply = scenario == "ambiguous-parent" || scenario == "changed-subject";
    const bool large = !reply && scenario != "new";
    const bool success = !large || scenario == "large";
    const auto uuid = [] { return QUuid::createUuid().toString(QUuid::WithoutBraces); };
    LocalDraft draft{.bcc = u"hidden@example.test"_s, .subject = u"New topic"_s,
                     .plainBody = u"Text"_s, .identityAddress = u"work@example.test"_s};
    if (reply) {
      draft.inReplyTo = u"<sender's+id@example.test>"_s;
      draft.references = draft.inReplyTo;
    }
    QByteArray file;
    if (large) {
      file = QByteArray(4 * 1024 * 1024, 'z');
      file[3500000] = 'x';
      draft.attachmentCount = 2;
      draft.attachments = QVector<DraftAttachment>{{uuid(), "large.bin", file},
                                                  {uuid(), "small.txt", "data"_ba}};
    }
    const auto message = prepareMessage(draft, uuid(), 1700000000000);
    QVERIFY(message);
    QVERIFY(!message->mime.contains("hidden@example.test"));
    const auto sender = HyprShelld::EmailIdentity::make(u"graph-user", draft.identityAddress);
    bool valid = true;
    QStringList calls;
    QByteArray received;
    Fixture profile;
    ApiMailAdapter adapter([&](const QNetworkRequest &request, const QByteArray &body) -> Reply {
      const auto url = request.url();
      const auto path = url.path();
      if (url.host() == u"outlook.office.com") {
        calls << "chunk";
        const auto start = received.size();
        received += body;
        valid &= !request.hasRawHeader("Authorization") && !request.hasRawHeader("Prefer") &&
                 request.rawHeader("Content-Range") == "bytes " + QByteArray::number(start) +
                     '-' + QByteArray::number(received.size() - 1) + '/' + QByteArray::number(file.size()) &&
                 request.header(QNetworkRequest::ContentLengthHeader).toLongLong() == body.size() &&
                 request.attribute(QNetworkRequest::DoNotBufferUploadDataAttribute).toBool() &&
                 request.attribute(QNetworkRequest::RedirectPolicyAttribute) ==
                     QNetworkRequest::ManualRedirectPolicy;
        if (scenario == "expired-upload")
          return {401, {}};
        if (received.size() == file.size())
          return {201, {}};
        return json({{"nextExpectedRanges", QJsonArray{QString::number(
            scenario == "bad-range" ? 1 : received.size())}}});
      }
      valid &= url.authority() == "graph.microsoft.com" &&
               request.rawHeader("Authorization") == "Bearer " + token;
      if (path == "/v1.0/me")
        return profile.microsoft(url);
      if (path.endsWith(u"/messages") && body.isEmpty()) {
        calls << "parent";
        valid &= QUrlQuery(url).queryItemValue("$filter", QUrl::FullyDecoded) ==
                 "internetMessageId eq '<sender''s+id@example.test>'";
        const QJsonObject item{{"id", "parent"}, {"internetMessageId", draft.inReplyTo},
            {"conversationId", "topic"}, {"subject", "Original"}, {"isDraft", false}};
        return json({{"value", scenario == "ambiguous-parent" ? QJsonArray{item, item}
                                                              : QJsonArray{item}}});
      }
      if (path.endsWith(u"/messages")) {
        calls << "create";
        const auto wire = QByteArray::fromBase64(body);
        valid &= wire.contains("\r\nTo: undisclosed-recipients:;\r\n") &&
                 wire.contains("\r\nBcc: hidden@example.test\r\n") &&
                 wire.contains("\r\nIn-Reply-To:") == reply &&
                 !wire.contains("Content-Disposition: attachment");
        return {201, json({{"id", "remote"}, {"changeKey", "first"}, {"isDraft", true}}).body};
      }
      if (path.endsWith(u"/createUploadSession")) {
        calls << "session";
        const auto item = QJsonDocument::fromJson(body).object()["AttachmentItem"].toObject();
        valid &= item["size"].toInteger() == file.size() && item["name"] == "large.bin";
        const auto host = scenario == "external-upload" ? u"unrelated.example.test"_s
                                                        : u"outlook.office.com"_s;
        return {201, json({{"uploadUrl", u"https://" + host +
            u"/api/v2.0/Users('u')/Messages('i')/AttachmentSessions('s')?token=test"}}).body};
      }
      if (path.endsWith(u"/attachments")) {
        calls << "attachment";
        valid &= QJsonDocument::fromJson(body).object()["contentBytes"] == "ZGF0YQ==";
        return {201, json({{"id", "small"}}).body};
      }
      if (path.endsWith(u"/remote")) {
        calls << "verify";
        const auto address = [](const QString &value) {
          return QJsonObject{{"emailAddress", QJsonObject{{"address", value}}}};
        };
        return json({{"id", "remote"}, {"isDraft", true}, {"from", address(draft.identityAddress)},
                     {"subject", draft.subject}, {"hasAttachments", large},
                     {"bccRecipients", QJsonArray{address(draft.bcc)}},
                     {"changeKey", large ? "final" : "first"}});
      }
      if (path.endsWith(u"/remote/send")) {
        calls << "send";
        return {202, {}};
      }
      valid = false;
      return {};
    });
    const auto result = adapter.submitGraph(token, *message, sender->id, [&](const QString &id) {
      calls << "checkpoint";
      return id == "remote";
    });
    QVERIFY(valid);
    QCOMPARE(result == SubmissionOutcome::Accepted, success);
    QCOMPARE(calls.count("parent"), reply ? 1 : 0);
    QCOMPARE(calls.count("create"), 1);
    QCOMPARE(calls.count("send"), success ? 1 : 0);
    QCOMPARE(calls.count("checkpoint"), success ? 1 : 0);
    if (scenario == "large") {
      QCOMPARE(received, file);
      QCOMPARE(calls.count("attachment"), 1);
    } else if (large) {
      QCOMPARE(calls.count("chunk"), scenario == "external-upload" ? 0 : 1);
    }
  }

  void graphLocalizedSpecialRolesAndPaging() {
    Fixture fixture;
    fixture.thread = u"AAQk0X+/6yQ="_s;
    const auto adapter = fixture.adapter("graph.microsoft.com");
    ImapPageRequest request;
    request.role = "sent";
    const auto first = adapter.sync(graph, token, request);
    QCOMPARE(first.status, Status::Ready);
    QCOMPARE(first.folders.size(), 4);
    QCOMPARE(first.folders.last().displayName,
             QString::fromUtf8("Posteingang/Alias"));
    QCOMPARE(first.folders.at(2).specialUse, Role::Trash);
    QVERIFY(first.selectedFolder);
    QCOMPARE(first.selectedFolder->displayName, "Gesendet");
    QCOMPARE(first.messages.first().nativeId, "one");
    QCOMPARE(first.messages.first().threadId, fixture.thread.toString());
    QCOMPARE(first.messages.first().to, QStringList{"alias@example.test"});
    QCOMPARE(first.messages.first().cc, QStringList{"alias@example.test"});
    QCOMPARE(first.messages.first().replyTo,
             QStringList{"\"Doe, Jo\" <jo@example.test>"});
    QCOMPARE(first.messages.first().rfcMessageId, "<graph@example.test>");
    QVERIFY(first.messages.first().references.isEmpty());
    QCOMPARE(first.messages.size(), 1);
    QCOMPARE(first.messages.first().recipients,
             QStringList({"alias@example.test"}));
    QVERIFY(first.messages.first().systemFlags & ImapMessageSeen);
    QVERIFY(first.messages.first().systemFlags & ImapMessageFlagged);
    request.pageToken = first.nextPageToken;
    QVERIFY(!request.pageToken.isEmpty());
    const auto second = adapter.sync(graph, token, request);
    QCOMPARE(second.status, Status::Ready);
    QVERIFY(second.pageComplete);
    QVERIFY(fixture.urls.last().toEncoded().contains("$skip=1"));
    QVERIFY(fixture.nested);
    // Resume a cursor saved before conversation IDs were requested. Only
    // that exact metadata projection is accepted in addition to the new one.
    request.pageToken.remove(u",conversationId"_s);
    QVERIFY(request.pageToken != first.nextPageToken);
    QCOMPARE(adapter.sync(graph, token, request).status, Status::Ready);
    request.pageToken.replace(u",flag"_s, u",flag,body"_s);
    QCOMPARE(adapter.sync(graph, token, request).status, Status::MalformedResponse);
    QVERIFY(fixture.validRequests);
  }

  void optionalConversationIds() {
    for (const auto &kind : {gmail, graph, fastmail}) {
      Fixture fixture;
      const auto adapter = fixture.adapter(kind == gmail ? "gmail.googleapis.com"
                                        : kind == graph ? "graph.microsoft.com" : "api.fastmail.com");
      ImapPageRequest request;
      request.role = "inbox";
      const auto check = [&](QJsonValue id, const QString &expected = {}) {
        fixture.thread = id;
        const auto result = adapter.sync(kind, token, request, nullptr, account);
        QCOMPARE(result.status, Status::Ready);
        QCOMPARE(result.messages.size(), 1);
        const auto &item = result.messages.first();
        QCOMPARE(item.threadId, expected);
        QVERIFY(!item.rfcMessageId.isEmpty());
        if (kind != graph)
          QVERIFY(!item.references.isEmpty());
      };
      const int limit = kind == graph ? 1024 : 255;
      check(QJsonValue::Undefined);
      check(QJsonValue::Null);
      check(14);
      check(u" Topic"_s);
      check(u"topic\n"_s);
      check(u"<id@example.test>"_s);
      check(QString(limit + 1, u'x'));
      check(QString(limit, u'x'), QString(limit, u'x'));
      if (kind == gmail) {
        fixture.listedThread = u"Topic"_s;
        check(u"topic"_s);
        check(u"Topic"_s, u"Topic"_s);
      }
      QVERIFY(fixture.validRequests);
    }
  }

  void malformedStructuredRecipients_data() {
    QTest::addColumn<QString>("kind");
    QTest::newRow("outlook") << graph;
    QTest::newRow("fastmail") << fastmail;
  }

  void malformedStructuredRecipients() {
    QFETCH(QString, kind);
    Fixture fixture;
    fixture.malformedRecipient = true;
    const auto adapter = fixture.adapter(kind == graph ? "graph.microsoft.com" : "api.fastmail.com");
    ImapPageRequest request;
    request.role = "inbox";
    const auto result = adapter.sync(kind, token, request, nullptr, account);
    QCOMPARE(result.status, Status::Ready);
    QCOMPARE(result.messages.size(), 1);
    const auto &message = result.messages.first();
    QCOMPARE(message.to.size(), 5);
    QCOMPARE(message.to.count("<>"), 4);
    QVERIFY(message.to.first().contains(u'@'));
    QVERIFY(fixture.validRequests);
  }

  void oversizedRecipientsAreLocalToOneMessage_data() {
    QTest::addColumn<QString>("kind");
    QTest::newRow("gmail") << gmail;
    QTest::newRow("outlook") << graph;
    QTest::newRow("fastmail") << fastmail;
  }

  void oversizedRecipientsAreLocalToOneMessage() {
    QFETCH(QString, kind);
    Fixture fixture;
    fixture.excessive = true;
    const auto adapter = fixture.adapter(kind == gmail ? "gmail.googleapis.com"
                                      : kind == graph ? "graph.microsoft.com" : "api.fastmail.com");
    ImapPageRequest request;
    request.role = "inbox";
    const auto result = adapter.sync(kind, token, request, nullptr, account);
    QCOMPARE(result.status, Status::Ready);
    QCOMPARE(result.messages.size(), 1);
    const auto &message = result.messages.first();
    QVERIFY(message.to == QStringList{"<incomplete>"});
    QVERIFY(!message.replyTo.isEmpty() && !message.sender.isEmpty() && !message.subject.isEmpty());
    QVERIFY(message.systemFlags & ImapMessageFlagged);
    QVERIFY(message.internalDateUtcMs > 0);
    QVERIFY(fixture.validRequests);
  }

  void replyHeadersAreBoundedAndDoNotExpandStructuredAddresses() {
    Fixture fixture;
    const auto google = fixture.adapter("gmail.googleapis.com");
    ImapPageRequest request;
    request.role = "inbox";
    fixture.gmailReferences.clear();
    const auto fallback = google.sync(gmail, token, request);
    QCOMPARE(fallback.status, Status::Ready);
    QCOMPARE(fallback.messages.first().references,
             QStringList{"<first@example.test>"});
    for (int i = 0; i < 50; ++i)
      fixture.gmailReferences += QStringLiteral("<id%1@example.test> ").arg(i);
    const auto longThread = google.sync(gmail, token, request);
    QCOMPARE(longThread.status, Status::Ready);
    const auto &ids = longThread.messages.first().references;
    QCOMPARE(ids.size(), 32);
    QCOMPARE(ids.first(), "<id18@example.test>");
    QCOMPARE(ids.last(), "<id49@example.test>");
    fixture.gmailReferences = QStringLiteral("<invalid> ");
    for (int i = 0; i < 6; ++i)
      fixture.gmailReferences +=
          QStringLiteral("<%1%2@example.test> ").arg(i).arg(QString(900, u'a'));
    fixture.gmailReferences += u'<' + QString(998, u'b') + u"@example.test>";
    fixture.gmailReply =
        "=?UTF-8?Q?other=40example.test=2C_Jo?= <jo@example.test>";
    const auto guarded = google.sync(gmail, token, request);
    QCOMPARE(guarded.status, Status::Ready);
    const auto &bounded = guarded.messages.first();
    QCOMPARE(bounded.references.size(), 4);
    QVERIFY(bounded.references.join(u' ').size() <= 4096);
    QCOMPARE(bounded.replyTo,
             QStringList{"\"other@example.test, Jo\" <jo@example.test>"});
    fixture.gmailReply = "person@example.test\r\nBcc: private@example.test";
    const auto malformed = google.sync(gmail, token, request);
    QCOMPARE(malformed.status, Status::MalformedResponse);
    QVERIFY(malformed.messages.isEmpty());

    const auto jmap = fixture.adapter("api.fastmail.com");
    fixture.jmapReply = QJsonArray{
        QJsonObject{{"email", "jo@example.test,other@example.test"}}};
    const auto unusable = jmap.sync(fastmail, token, request, nullptr, account);
    QCOMPARE(unusable.status, Status::Ready);
    QCOMPARE(unusable.messages.size(), 1);
    QVERIFY(unusable.messages.first().replyTo == QStringList{"<>"});
    const auto omitted = [&] {
      const auto result = jmap.sync(fastmail, token, request, nullptr, account);
      QCOMPARE(result.status, Status::Ready);
      QCOMPARE(result.messages.size(), 1);
      QVERIFY(result.messages.first().replyTo == QStringList{"<incomplete>"});
    };
    fixture.jmapReply = {};
    for (int i = 0; i < 257; ++i)
      fixture.jmapReply.append(QJsonObject{{"email", "jo@example.test"}});
    omitted();
    fixture.jmapReply = {};
    for (int i = 0; i < 5; ++i)
      fixture.jmapReply.append(QJsonObject{{"email", "jo@example.test"},
                                           {"name", QString(7000, u'x')}});
    omitted();
    QVERIFY(fixture.validRequests);
  }

  void gmailReadsBothAlternativesAndSkipsAttachments() {
    Fixture fixture;
    const auto adapter = fixture.adapter("gmail.googleapis.com");
    const auto request = bodyRequest(adapter.sync(gmail, token, {}));
    QVERIFY(request.body);
    fixture.urls.clear();
    const auto markup = "<p>Hello</p><img src='https://example.test/pixel'>"_ba;
    const QJsonObject html{{"mimeType", "text/html"},
                           {"body", dataPart(markup)}};
    const QJsonObject named{
        {"mimeType", "text/plain"},
        {"filename", "file.txt"},
        {"body", QJsonObject{{"size", 4}, {"attachmentId", "unwanted"}}}};
    const QJsonObject disposition{
        {"mimeType", "text/plain"},
        {"headers", QJsonArray{QJsonObject{{"name", "Content-Disposition"},
                                           {"value", "attachment"}}}},
        {"body", dataPart("private attachment")}};
    const QJsonObject inlineText{
        {"mimeType", "text/plain"},
        {"headers",
         QJsonArray{QJsonObject{{"name", "Content-Type"},
                                {"value", "text/plain; charset=ISO-8859-1"}}}},
        {"body", dataPart("caf\xe9\r\nmail")}};
    const QJsonObject alternative{{"mimeType", "multipart/alternative"},
                                  {"parts", QJsonArray{html, inlineText}}};
    const QJsonObject nested{{"mimeType", "message/rfc822"},
                             {"parts", QJsonArray{inlineText}}};
    const QJsonObject mixed{
        {"mimeType", "multipart/mixed"},
        {"parts", QJsonArray{named, disposition, nested, alternative}}};
    fixture.readMessage = QJsonObject{
        {"id", "abc"}, {"labelIds", QJsonArray{"INBOX"}}, {"payload", mixed}};
    const auto result = adapter.sync(gmail, token, request);
    QCOMPARE(result.status, Status::Ready);
    QCOMPARE(result.body.state, BodyState::Html);
    QCOMPARE(result.body.htmlText, QString::fromUtf8(markup));
    QCOMPARE(result.body.plainText, u"café\nmail"_s);
    QVERIFY(result.messages.isEmpty() && result.folders.isEmpty());
    QCOMPARE(fixture.urls.size(), 1);

    (*fixture.readMessage)["payload"] = html;
    const auto noPlain = adapter.sync(gmail, token, request);
    QCOMPARE(noPlain.body.state, BodyState::Html);
    QCOMPARE(noPlain.body.htmlText, QString::fromUtf8(markup));
    QVERIFY(noPlain.body.plainText.isEmpty());
    fixture.inlinePart = dataPart("plain");
    (*fixture.readMessage)["payload"] = QJsonObject{
        {"mimeType", "text/plain"},
        {"body", QJsonObject{{"size", 5}, {"attachmentId", "inline"}}}};
    const auto external = adapter.sync(gmail, token, request);
    QCOMPARE(external.body.plainText, "plain");
    QCOMPARE(fixture.urls.size(), 4);
    QVERIFY(fixture.validRequests);
  }

  void gmailKeepsUsableAlternativeAndSkipsRelatedResources() {
    Fixture fixture;
    const auto adapter = fixture.adapter("gmail.googleapis.com");
    const auto request = bodyRequest(adapter.sync(gmail, token, {}));
    QVERIFY(request.body);
    fixture.urls.clear();
    const QJsonObject plain{{"mimeType", "text/plain"},
                            {"body", dataPart("Fallback")}};
    const auto read = [&](QJsonObject other) {
      fixture.readMessage = QJsonObject{
          {"id", "abc"},
          {"labelIds", QJsonArray{"INBOX"}},
          {"payload", QJsonObject{{"mimeType", "multipart/alternative"},
                                  {"parts", QJsonArray{plain, other}}}}};
      return adapter.sync(gmail, token, request);
    };
    const QJsonObject large{{"size", maximumHtmlBodyBytes + 1},
                            {"attachmentId", "oversized"}};
    const QJsonObject file{{"size", 12}, {"attachmentId", "file"}};
    const QJsonObject malformed{{"size", 1}, {"data", "invalid"}};
    for (const auto &body : {large, malformed, dataPart("\xff"),
                             dataPart(QByteArray("a\0b", 3))}) {
      const auto result = read({{"mimeType", "text/html"}, {"body", body}});
      QCOMPARE(result.status, Status::Ready);
      QCOMPARE(result.body.state, BodyState::PlainText);
      QCOMPARE(result.body.plainText, "Fallback");
      QVERIFY(result.body.htmlText.isEmpty());
    }
    QCOMPARE(read({{"mimeType", "text/html"},
                   {"filename", "file.html"},
                   {"body", file}})
                 .body.state,
             BodyState::PlainText);
    QCOMPARE(read({{"mimeType", "text/html"},
                   {"headers",
                    QJsonArray{QJsonObject{{"name", "Content-Disposition"},
                                           {"value", "attachment"}}}},
                   {"body", file}})
                 .body.state,
             BodyState::PlainText);
    QCOMPARE(fixture.urls.size(), 6);

    const QJsonObject html{
        {"mimeType", "text/html"},
        {"body", QJsonObject{{"size", 11}, {"attachmentId", "inline"}}}};
    fixture.inlinePart = dataPart("<b>News</b>");
    const QJsonObject resource{{"mimeType", "text/html"}, {"body", file}};
    const auto related = read({{"mimeType", "multipart/related"},
                               {"parts", QJsonArray{html, resource}}});
    QCOMPARE(related.body.state, BodyState::Html);
    QCOMPARE(related.body.htmlText, "<b>News</b>");
    QCOMPARE(related.body.plainText, "Fallback");
    QCOMPARE(fixture.urls.size(), 8);
    QVERIFY(fixture.validRequests);
  }

  void gmailRejectsStaleAndMalformedReferences() {
    Fixture fixture;
    const auto adapter = fixture.adapter("gmail.googleapis.com");
    auto request = bodyRequest(adapter.sync(gmail, token, {}));
    QVERIFY(request.body);
    fixture.urls.clear();
    ++request.body->uid;
    QCOMPARE(adapter.sync(gmail, token, request).status, Status::Invalid);
    --request.body->uid;
    request.role = "inbox";
    QCOMPARE(adapter.sync(gmail, token, request).status, Status::Invalid);
    request.role.clear();
    QVERIFY(fixture.urls.isEmpty());
    fixture.readMessage =
        QJsonObject{{"id", "abc"}, {"labelIds", QJsonArray{"INBOX"}}};
    auto read = [&](QJsonObject body) {
      (*fixture.readMessage)["payload"] =
          QJsonObject{{"mimeType", "text/plain"}, {"body", body}};
      return adapter.sync(gmail, token, request);
    };
    QCOMPARE(
        read({{"size", maximumPlainBodyBytes + 1}, {"attachmentId", "inline"}})
            .body.state,
        BodyState::TooLarge);
    QCOMPARE(read({{"size", 4}, {"attachmentId", ".."}}).status,
             Status::MalformedResponse);
    QCOMPARE(read({{"size", 1}, {"data", "??"}}).status,
             Status::MalformedResponse);
    QCOMPARE(read({{"size", 2}, {"data", "YQ"}}).status,
             Status::MalformedResponse);
    QCOMPARE(read(dataPart("\xff")).status, Status::MalformedResponse);
    QCOMPARE(read(dataPart(QByteArray("a\0b", 3))).status,
             Status::MalformedResponse);
    (*fixture.readMessage)["labelIds"] = QJsonArray{"other"};
    QCOMPARE(read(dataPart("moved")).status, Status::FolderUnavailable);
    (*fixture.readMessage)["labelIds"] = QJsonArray{"INBOX"};
    (*fixture.readMessage)["id"] = "wrong";
    QCOMPARE(read(dataPart("wrong")).status, Status::MalformedResponse);
    QCOMPARE(fixture.urls.size(), 8);
    QVERIFY(fixture.validRequests);
  }

  void fastmailReadsOnlyTextBodyPartsForTheSelectedMailbox() {
    Fixture fixture;
    const auto adapter = fixture.adapter("api.fastmail.com");
    ImapPageRequest headers;
    headers.folderServerIdentity = "alias";
    const auto request =
        bodyRequest(adapter.sync(fastmail, token, headers, nullptr, account));
    QVERIFY(request.body);
    fixture.urls.clear();
    const auto read = [&] {
      return adapter.sync(fastmail, token, request, nullptr, account);
    };
    const QJsonArray parts{QJsonObject{{"partId", "1"}, {"type", "text/plain"}},
                           QJsonObject{{"partId", "2"}, {"type", "text/html"}},
                           QJsonObject{{"partId", "3"},
                                       {"type", "text/plain"},
                                       {"disposition", "attachment"}},
                           QJsonObject{{"partId", "4"},
                                       {"type", "text/plain"},
                                       {"name", "att.txt"}},
                           QJsonObject{{"partId", "5"},
                                       {"type", "text/plain"},
                                       {"disposition", "inline"}}};
    QJsonObject value{{"value", "Hello\r\nworld"},
                      {"isEncodingProblem", false},
                      {"isTruncated", false}};
    const QJsonObject other{{"value", "More"},
                            {"isEncodingProblem", false},
                            {"isTruncated", false}};
    fixture.readMessage =
        QJsonObject{{"id", "mail1"},
                    {"mailboxIds", QJsonObject{{"alias", true}}},
                    {"textBody", parts},
                    {"htmlBody", QJsonArray{}},
                    {"bodyValues", QJsonObject{{"1", value}, {"5", other}}}};
    const auto result = read();
    QCOMPARE(result.status, Status::Ready);
    QCOMPARE(result.body.plainText, "Hello\nworld\nMore");
    QCOMPARE(fixture.urls.size(), 3);
    value["isTruncated"] = true;
    (*fixture.readMessage)["bodyValues"] =
        QJsonObject{{"1", other}, {"5", value}};
    const auto tooLarge = read();
    QCOMPARE(tooLarge.body.state, BodyState::TooLarge);
    QVERIFY(tooLarge.body.plainText.isEmpty());
    value["isEncodingProblem"] = true;
    (*fixture.readMessage)["bodyValues"] =
        QJsonObject{{"1", other}, {"5", value}};
    const auto bad = read();
    QCOMPARE(bad.status, Status::MalformedResponse);
    QVERIFY(bad.body.plainText.isEmpty());
    (*fixture.readMessage)["textBody"] = QJsonArray{};
    QCOMPARE(read().body.state, BodyState::NoPlainText);
    (*fixture.readMessage)["mailboxIds"] = QJsonObject{{"primary", true}};
    QCOMPARE(read().status, Status::FolderUnavailable);
    fixture.wrongAccount = true;
    const auto count = fixture.urls.size();
    QCOMPARE(read().status, Status::MalformedResponse);
    QCOMPARE(fixture.urls.size(), count + 1);
    QVERIFY(fixture.validRequests);
  }

  void fastmailKeepsIndependentInlineAlternatives() {
    Fixture fixture;
    const auto adapter = fixture.adapter("api.fastmail.com");
    ImapPageRequest headers;
    headers.folderServerIdentity = "alias";
    const auto request =
        bodyRequest(adapter.sync(fastmail, token, headers, nullptr, account));
    QVERIFY(request.body);
    fixture.urls.clear();
    const auto read = [&] {
      return adapter.sync(fastmail, token, request, nullptr, account);
    };
    const QJsonObject plain{{"partId", "1"}, {"type", "text/plain"}};
    const QJsonObject html{{"partId", "2"}, {"type", "text/html"}};
    const QJsonObject file{
        {"partId", "3"}, {"type", "text/html"}, {"name", "attachment.html"}};
    const QJsonObject attachment{
        {"partId", "4"}, {"type", "text/html"}, {"disposition", "attachment"}};
    const QJsonObject value{{"value", "Text"},
                            {"isEncodingProblem", false},
                            {"isTruncated", false}};
    QJsonObject rich{{"value", "<p>Rich</p>"},
                     {"isEncodingProblem", false},
                     {"isTruncated", false}};
    fixture.readMessage = QJsonObject{
        {"id", "mail1"},
        {"mailboxIds", QJsonObject{{"alias", true}}},
        {"textBody", QJsonArray{plain}},
        {"htmlBody", QJsonArray{html, file, attachment}},
        {"bodyValues",
         QJsonObject{{"1", value}, {"2", rich}, {"3", value}, {"4", value}}}};
    const auto both = read();
    QCOMPARE(both.status, Status::Ready);
    QCOMPARE(both.body.state, BodyState::Html);
    QCOMPARE(both.body.plainText, "Text");
    QCOMPARE(both.body.htmlText, "<p>Rich</p>");
    QCOMPARE(fixture.urls.size(), 3);
    (*fixture.readMessage)["textBody"] = QJsonArray{html};
    const auto only = read();
    QCOMPARE(only.body.state, BodyState::Html);
    QVERIFY(only.body.plainText.isEmpty());
    QCOMPARE(only.body.htmlText, "<p>Rich</p>");
    rich["isTruncated"] = true;
    (*fixture.readMessage)["bodyValues"] =
        QJsonObject{{"1", value}, {"2", rich}};
    QCOMPARE(read().body.state, BodyState::TooLarge);
    (*fixture.readMessage)["textBody"] = QJsonArray{plain};
    const auto partial = read();
    QCOMPARE(partial.body.state, BodyState::PlainText);
    QCOMPARE(partial.body.plainText, "Text");
    QVERIFY(partial.body.htmlText.isEmpty());
    rich["isTruncated"] = false;
    rich["isEncodingProblem"] = true;
    (*fixture.readMessage)["bodyValues"] =
        QJsonObject{{"1", value}, {"2", rich}};
    QCOMPARE(read().body.state, BodyState::PlainText);
    (*fixture.readMessage)["htmlBody"] = QJsonArray{html, html};
    const auto duplicate = read();
    QCOMPARE(duplicate.status, Status::MalformedResponse);
    QVERIFY(duplicate.body.plainText.isEmpty() &&
            duplicate.body.htmlText.isEmpty());
    QVERIFY(fixture.validRequests);
  }

  void graphRequestsHtmlWithImmutableMessageAndFolder() {
    Fixture fixture;
    const auto adapter = fixture.adapter("graph.microsoft.com");
    ImapPageRequest headers;
    headers.role = "sent";
    const auto request = bodyRequest(adapter.sync(graph, token, headers));
    QVERIFY(request.body);
    fixture.urls.clear();
    fixture.readMessage =
        QJsonObject{{"id", "one"}, {"parentFolderId", "sentitems-id"}};
    const auto read = [&](const QString &type, const QString &text) {
      (*fixture.readMessage)["body"] =
          QJsonObject{{"contentType", type}, {"content", text}};
      return adapter.sync(graph, token, request);
    };
    const auto plain = read("text", "Hello <b>literal</b>\r\nworld");
    QCOMPARE(plain.status, Status::Ready);
    QCOMPARE(plain.body.plainText, "Hello <b>literal</b>\nworld");
    QCOMPARE(fixture.urls.size(), 1);
    const auto html = read("html", "<p>News</p>");
    QCOMPARE(html.body.state, BodyState::Html);
    QCOMPARE(html.body.htmlText, "<p>News</p>");
    QVERIFY(html.body.plainText.isEmpty());
    QString large(maximumPlainBodyBytes / 2, u'é');
    QCOMPARE(read("text", large).body.state, BodyState::PlainText);
    large += u'!';
    const auto excess = read("text", large);
    QCOMPARE(excess.body.state, BodyState::TooLarge);
    QVERIFY(excess.body.plainText.isEmpty());
    fixture.graphPlain =
        QJsonObject{{"id", "one"},
                    {"parentFolderId", "sentitems-id"},
                    {"body", QJsonObject{{"contentType", "text"},
                                         {"content", "Converted"}}}};
    const auto before = fixture.urls.size();
    const auto fallback = read("html", large);
    QCOMPARE(fixture.urls.size(), before + 2);
    QCOMPARE(fallback.body.state, BodyState::PlainText);
    QCOMPARE(fallback.body.plainText, "Converted");
    QVERIFY(fallback.body.htmlText.isEmpty());
    (*fixture.graphPlain)["parentFolderId"] = "another";
    const auto stale = read("html", large);
    QCOMPARE(stale.status, Status::FolderUnavailable);
    QVERIFY(stale.body.plainText.isEmpty() && stale.body.htmlText.isEmpty());
    (*fixture.readMessage)["parentFolderId"] = "moved";
    QCOMPARE(read("text", "Moved").status, Status::FolderUnavailable);
    QVERIFY(fixture.validRequests);
  }

  void inlineAttachmentsFetchedOnlyWhenSelected_data() {
    QTest::addColumn<QString>("provider");
    QTest::addColumn<QString>("host");
    QTest::addColumn<bool>("contact");
    for (bool contact : {false, true}) {
      QTest::newRow(contact ? "gmail-contact" : "gmail-calendar") << gmail << u"gmail.googleapis.com"_s << contact;
      QTest::newRow(contact ? "graph-contact" : "graph-calendar") << graph << u"graph.microsoft.com"_s << contact;
      QTest::newRow(contact ? "fastmail-contact" : "fastmail-calendar") << fastmail << u"api.fastmail.com"_s << contact;
    }
  }

  void inlineAttachmentsFetchedOnlyWhenSelected() {
    QFETCH(QString, provider);
    QFETCH(QString, host);
    QFETCH(bool, contact);
    Fixture fixture;
    const auto adapter = fixture.adapter(host);
    const auto binding = provider == fastmail ? account : QString{};
    ImapPageRequest headers;
    if (provider == fastmail)
      headers.folderServerIdentity = "alias";
    else if (provider == graph)
      headers.role = "inbox";
    auto request = bodyRequest(adapter.sync(provider, token, headers, nullptr, binding));
    QVERIFY(request.body);
    fixture.urls.clear();
    const auto mime = contact ? u"text/vcard"_s : u"text/calendar"_s;
    const auto data = contact ? "BEGIN:VCARD\r\nVERSION:4.0\r\nFN:Alex\r\nEND:VCARD\r\n"_ba : "BEGIN:VCALENDAR\r\nEND:VCALENDAR\r\n"_ba;
    if (provider == gmail) {
      const QJsonArray disposition{QJsonObject{{"name", "Content-Disposition"}, {"value", "inline"}}};
      const QJsonObject calendar{{"partId", "1"}, {"mimeType", mime},
          {"headers", disposition}, {"body", QJsonObject{{"size", data.size()}, {"attachmentId", "inline"}}}};
      const QJsonObject resource{{"partId", "2"}, {"mimeType", "image/png"},
          {"headers", disposition}, {"body", dataPart("resource")}};
      fixture.readMessage = QJsonObject{{"id", "abc"}, {"labelIds", QJsonArray{"INBOX"}},
          {"payload", QJsonObject{{"mimeType", "multipart/mixed"}, {"parts", QJsonArray{calendar, resource}}}}};
      fixture.inlinePart = dataPart(data);
    } else if (provider == graph) {
      fixture.readMessage = QJsonObject{{"id", "one"}, {"parentFolderId", "inbox-id"}, {"hasAttachments", true}};
      const QJsonObject file{{"@odata.type", "#microsoft.graph.fileAttachment"}, {"id", "file="},
          {"size", data.size()}, {"isInline", true}, {"contentType", contact ? "text/x-vcard; charset=UTF-8" : "text/calendar; method=REQUEST"}};
      auto image = file;
      image["contentType"] = "image/png";
      fixture.graphFiles = {{"value", QJsonArray{image, file}}};
      fixture.raw = {200, data};
    } else {
      const QJsonObject file{{"partId", "2"}, {"type", mime.toUpper()}, {"disposition", "inline"},
          {"size", data.size()}, {"blobId", "GTEST"}};
      fixture.readMessage = QJsonObject{{"id", "mail1"}, {"mailboxIds", QJsonObject{{"alias", true}}},
          {"attachments", QJsonArray{file}}, {"textBody", QJsonArray{}}, {"htmlBody", QJsonArray{}}};
      fixture.blob = QJsonObject{{"id", "GTEST"}, {"size", data.size()},
          {"data:asBase64", QString::fromLatin1(data.toBase64())}};
    }
    const auto listing = adapter.sync(provider, token, request, nullptr, binding);
    QCOMPARE(listing.status, Status::Ready);
    QCOMPARE(listing.body.state, BodyState::NoPlainText);
    QVERIFY(!listing.body.file);
    QCOMPARE(listing.body.attachments.size(), 1);
    const auto &part = listing.body.attachments.first();
    QCOMPARE(part.name, contact ? "contact.vcf" : "invitation.ics");
    QCOMPARE(part.mimeType, mime);
    QVERIFY(part.downloadable);
    const int listingRequests = provider == gmail ? 1 : provider == fastmail ? 3 : 2;
    QCOMPARE(fixture.urls.size(), listingRequests);
    request.body->attachmentId = part.id;
    fixture.selectingFile = true;
    const auto download = adapter.sync(provider, token, request, nullptr, binding);
    QCOMPARE(download.status, Status::Ready);
    QVERIFY(download.body.file && *download.body.file == data);
    QCOMPARE(fixture.urls.size(), 2 * listingRequests + 1);
    QVERIFY(fixture.validRequests);
  }

  void gmailListsFilesAfterBodyAndFetchesOnlyTheSelection() {
    Fixture fixture;
    const auto adapter = fixture.adapter("gmail.googleapis.com");
    auto request = bodyRequest(adapter.sync(gmail, token, {}));
    QVERIFY(request.body);
    fixture.urls.clear();
    const QByteArray bytes("a\0b\xfa\xef", 5);
    const QJsonObject text{{"mimeType", "text/plain"},
                           {"body", dataPart("Body")}};
    QJsonObject separate{
        {"partId", "1"},
        {"mimeType", "application/pdf"},
        {"filename", "Report.pdf"},
        {"body", QJsonObject{{"size", 5}, {"attachmentId", "old-locator"}}}};
    const QJsonObject embedded{{"partId", "2"},
                               {"mimeType", "text/plain"},
                               {"filename", "../file"},
                               {"body", dataPart("private")}};
    const QJsonObject empty{{"partId", "3"},
                            {"mimeType", "application/octet-stream"},
                            {"filename", "zero"},
                            {"body", QJsonObject{{"size", 0}}}};
    auto message = [&] {
      fixture.readMessage = QJsonObject{
          {"id", "abc"},
          {"labelIds", QJsonArray{"INBOX"}},
          {"payload", QJsonObject{{"mimeType", "multipart/mixed"},
                                  {"parts", QJsonArray{text, separate, embedded,
                                                       empty}}}}};
    };
    message();
    const auto read = adapter.sync(gmail, token, request);
    QCOMPARE(read.status, Status::Ready);
    QCOMPARE(read.body.plainText, "Body");
    QVERIFY(!read.body.file);
    QCOMPARE(read.body.attachments.size(), 3);
    const auto file = read.body.attachments.first();
    QCOMPARE(file.name, "Report.pdf");
    QVERIFY(!QUuid::fromString(file.id).isNull());
    QCOMPARE(file.size, 5);
    QCOMPARE(read.body.attachments.at(1).name, "Attachment");
    QCOMPARE(fixture.urls.size(), 1);

    request.body->attachmentId = file.id;
    separate["body"] = QJsonObject{{"size", 5}, {"attachmentId", "inline"}};
    message();
    fixture.inlinePart = dataPart(bytes);
    QList<int> progress;
    request.body->progress = [&](int percent) { progress << percent; };
    const auto download = adapter.sync(gmail, token, request);
    QCOMPARE(download.status, Status::Ready);
    QCOMPARE(download.body.attachments, QList<ReceivedPart>{file});
    QVERIFY(download.body.file && *download.body.file == bytes);
    QVERIFY(download.body.plainText.isEmpty() &&
            download.body.htmlText.isEmpty());
    QCOMPARE(fixture.urls.size(), 3);
    QVERIFY(fixture.urls.last().path().endsWith("/attachments/inline"));
    QCOMPARE(progress, QList<int>({99, 100}));

    fixture.inlinePart = dataPart("shorter");
    const auto invalid = adapter.sync(gmail, token, request);
    QCOMPARE(invalid.status, Status::MalformedResponse);
    QVERIFY(!invalid.body.file);
    fixture.inlinePart = QJsonObject{{"size", 5}, {"data", "***"}};
    QCOMPARE(adapter.sync(gmail, token, request).status,
             Status::MalformedResponse);
    fixture.urls.clear();
    separate["partId"] = "wrong";
    message();
    QCOMPARE(adapter.sync(gmail, token, request).status,
             Status::FolderUnavailable);
    separate["partId"] = "1";
    separate["filename"] = "new.pdf";
    message();
    QCOMPARE(adapter.sync(gmail, token, request).status,
             Status::FolderUnavailable);
    request.body->attachmentId = read.body.attachments.at(1).id;
    const auto small = adapter.sync(gmail, token, request);
    QVERIFY(small.body.file && *small.body.file == "private");
    request.body->attachmentId = read.body.attachments.at(2).id;
    const auto zero = adapter.sync(gmail, token, request);
    QVERIFY(zero.body.file && zero.body.file->isEmpty());
    QCOMPARE(fixture.urls.size(), 4);
    QVERIFY(fixture.validRequests);
  }

  void gmailEnforcesDecodedByteAndFileCountLimits() {
    Fixture fixture;
    const auto adapter = fixture.adapter("gmail.googleapis.com");
    auto request = bodyRequest(adapter.sync(gmail, token, {}));
    QVERIFY(request.body);
    constexpr int maxBytes = HyprShelld::EmailAttachment::maxFileBytes;
    constexpr int maxFiles = HyprShelld::EmailAttachment::maxFiles;
    QJsonArray parts;
    for (int i = 0; i <= maxFiles; ++i) {
      parts.append(QJsonObject{
          {"partId", QString::number(i)},
          {"mimeType", "application/pdf"},
          {"filename", "report.pdf"},
          {"body",
           QJsonObject{{"size", maxBytes + i},
                       {"attachmentId", i == 0 ? "inline" : "oversized"}}}});
    }
    fixture.readMessage =
        QJsonObject{{"id", "abc"},
                    {"labelIds", QJsonArray{"INBOX"}},
                    {"payload", QJsonObject{{"mimeType", "multipart/mixed"},
                                            {"parts", parts}}}};
    const auto read = adapter.sync(gmail, token, request);
    QCOMPARE(read.body.state, BodyState::NoPlainText);
    QCOMPARE(read.body.attachments.size(), maxFiles);
    QVERIFY(read.body.moreAttachments);
    QVERIFY(read.body.attachments.first().downloadable);
    QVERIFY(!read.body.attachments.at(1).downloadable);
    fixture.urls.clear();
    request.body->attachmentId = read.body.attachments.at(1).id;
    QCOMPARE(adapter.sync(gmail, token, request).status,
             Status::BoundsExceeded);
    QCOMPARE(fixture.urls.size(), 1);
    request.body->attachmentId = read.body.attachments.first().id;
    fixture.inlinePart = dataPart(QByteArray(maxBytes, '\xfe'));
    const auto large = adapter.sync(gmail, token, request);
    QVERIFY(large.body.file && large.body.file->size() == maxBytes);
    QVERIFY(fixture.validRequests);
  }

  void graphDownloadsFilesOnlyAndRechecksTheParentOnRetry() {
    Fixture fixture;
    const auto adapter = fixture.adapter("graph.microsoft.com");
    ImapPageRequest headers;
    headers.role = "inbox";
    auto request = bodyRequest(adapter.sync(graph, token, headers));
    QVERIFY(request.body);
    fixture.urls.clear();
    fixture.readMessage = QJsonObject{
        {"id", "one"},
        {"parentFolderId", "inbox-id"},
        {"hasAttachments", true},
        {"body", QJsonObject{{"contentType", "text"}, {"content", "Hello"}}}};
    const QJsonObject file{{"@odata.type", "#microsoft.graph.fileAttachment"},
                           {"id", "file="},
                           {"name", "photo.png"},
                           {"size", 4},
                           {"isInline", false},
                           {"contentType", "image/png"}};
    auto resource = file;
    resource["isInline"] = true;
    auto reference = file;
    reference["@odata.type"] = "#microsoft.graph.referenceAttachment";
    reference["sourceUrl"] = "https://example.test/file";
    auto item = file;
    item["@odata.type"] = "#microsoft.graph.itemAttachment";
    fixture.graphFiles = {
        {"value", QJsonArray{resource, reference, item, file}}};
    const auto read = adapter.sync(graph, token, request);
    QCOMPARE(read.body.plainText, "Hello");
    QCOMPARE(read.body.attachments.size(), 1);
    QCOMPARE(fixture.urls.size(), 2);
    QVERIFY(!read.body.file);
    (*fixture.readMessage)["body"] = QJsonValue::Null;
    const auto noText = adapter.sync(graph, token, request);
    QCOMPARE(noText.body.state, BodyState::NoPlainText);
    QCOMPARE(noText.body.attachments, read.body.attachments);
    request.body->attachmentId = read.body.attachments.first().id;
    fixture.selectingFile = true;
    fixture.raw = {200, QByteArray("a\0b\xfc", 4)};
    auto *stop = g_cancellable_new();
    request.body->progress = [stop](int percent) {
      if (percent > 0 && percent < 100)
        g_cancellable_cancel(stop);
    };
    const auto cancelled = adapter.sync(graph, token, request, stop);
    g_object_unref(stop);
    QCOMPARE(cancelled.status, Status::Cancelled);
    QVERIFY(!cancelled.body.file && cancelled.body.attachments.isEmpty());
    request.body->progress = {};
    const auto retried = adapter.sync(graph, token, request);
    QVERIFY(retried.body.file && *retried.body.file == fixture.raw.body);
    fixture.raw = {200, "oversize"};
    QCOMPARE(adapter.sync(graph, token, request).status,
             Status::BoundsExceeded);
    fixture.raw = {200, "few"};
    QCOMPARE(adapter.sync(graph, token, request).status,
             Status::MalformedResponse);
    fixture.raw = {302, "move"};
    QCOMPARE(adapter.sync(graph, token, request).status, Status::ProtocolError);
    fixture.graphFiles["value"] = QJsonArray{file, file};
    const auto ambiguous = adapter.sync(graph, token, request);
    QVERIFY(ambiguous.status != Status::Ready && !ambiguous.body.file);
    fixture.graphFiles["@odata.nextLink"] =
        "https://unrelated.example.test/attachments";
    QCOMPARE(adapter.sync(graph, token, request).status,
             Status::MalformedResponse);
    fixture.graphFiles.remove("@odata.nextLink");
    fixture.urls.clear();
    fixture.graphFiles["value"] = QJsonArray{item};
    QCOMPARE(adapter.sync(graph, token, request).status,
             Status::FolderUnavailable);
    QCOMPARE(fixture.urls.size(), 2);
    (*fixture.readMessage)["parentFolderId"] = "moved";
    QCOMPARE(adapter.sync(graph, token, request).status,
             Status::FolderUnavailable);
    QCOMPARE(fixture.urls.size(), 3);
    QVERIFY(fixture.validRequests);
  }

  void fastmailBindsBlobsToTheSelectedMessageAndLeaseHost() {
    Fixture fixture;
    const auto adapter = fixture.adapter("api.fastmail.com");
    ImapPageRequest headers;
    headers.folderServerIdentity = "alias";
    auto request =
        bodyRequest(adapter.sync(fastmail, token, headers, nullptr, account));
    QVERIFY(request.body);
    auto sync = [&] {
      return adapter.sync(fastmail, token, request, nullptr, account);
    };
    fixture.urls.clear();
    QJsonObject file{{"partId", "2"},
                     {"name", "letter.pdf"},
                     {"size", 5},
                     {"type", "application/pdf"},
                     {"blobId", "GTEST"}};
    fixture.readMessage =
        QJsonObject{{"id", "mail1"},
                    {"mailboxIds", QJsonObject{{"alias", true}}},
                    {"attachments", QJsonArray{file}},
                    {"textBody", QJsonArray{}},
                    {"htmlBody", QJsonArray{}}};
    fixture.downloadUrl =
        "https://example.test/jmap/download/{accountId}/{blobId}/{name}";
    const auto blocked = sync();
    QCOMPARE(blocked.body.attachments.size(), 1);
    QVERIFY(!blocked.body.attachments.first().downloadable);
    const QByteArray bytes("x\xff\x00\xfa!", 5);
    fixture.blob =
        QJsonObject{{"id", "GTEST"},
                    {"size", 5},
                    {"data:asBase64", QString::fromLatin1(bytes.toBase64())}};
    const auto read = sync();
    QCOMPARE(read.body.state, BodyState::NoPlainText);
    QCOMPARE(read.body.attachments.size(), 1);
    QVERIFY(read.body.attachments.first().downloadable);
    QVERIFY(!read.body.file);
    QCOMPARE(fixture.urls.size(), 6);
    request.body->attachmentId = read.body.attachments.first().id;
    fixture.selectingFile = true;
    QList<int> progress;
    request.body->progress = [&](int percent) { progress << percent; };
    const auto download = sync();
    QVERIFY(download.body.file && *download.body.file == bytes);
    QCOMPARE(progress, QList<int>({99, 100}));
    QCOMPARE(fixture.urls.size(), 10);
    (*fixture.blob)["id"] = "another";
    QCOMPARE(sync().status, Status::MalformedResponse);
    (*fixture.blob)["id"] = "GTEST";
    (*fixture.blob)["isTruncated"] = true;
    QCOMPARE(sync().status, Status::MalformedResponse);
    fixture.blob.reset();
    fixture.urls.clear();
    const auto rejected = sync();
    QVERIFY(rejected.status != Status::Ready && !rejected.body.file);
    QCOMPARE(fixture.urls.size(), 3);
    fixture.downloadUrl = "https://api.fastmail.com/jmap/download/{accountId}/"
                          "{blobId}/{name}?type={type}";
    fixture.raw = {200, bytes};
    progress.clear();
    const auto direct = sync();
    QVERIFY(direct.body.file && *direct.body.file == bytes);
    QCOMPARE(progress, QList<int>({99, 100}));
    file["blobId"] = "another";
    (*fixture.readMessage)["attachments"] = QJsonArray{file};
    fixture.urls.clear();
    QCOMPARE(sync().status, Status::FolderUnavailable);
    QCOMPARE(fixture.urls.size(), 3);
    QVERIFY(fixture.validRequests);
  }

  void missingDeniedAndCancelledReadsPublishNoContent() {
    Fixture fixture;
    const auto headers =
        fixture.adapter("gmail.googleapis.com").sync(gmail, token, {});
    const auto request = bodyRequest(headers);
    QVERIFY(request.body);
    auto *cancel = g_cancellable_new();
    int calls = 0;
    ApiMailAdapter adapter([&](const QNetworkRequest &, const QByteArray &) {
      if (++calls == 1)
        return Reply{404, "deleted"};
      if (calls == 2)
        return Reply{403, "provider detail"};
      g_cancellable_cancel(cancel);
      return json({{"id", "abc"},
                   {"labelIds", QJsonArray{"INBOX"}},
                   {"payload", QJsonObject{{"mimeType", "text/html"},
                                           {"body", dataPart("cancelled")}}}});
    });
    for (const auto status :
         {Status::FolderUnavailable, Status::AuthenticationRejected,
          Status::Cancelled}) {
      const auto result = adapter.sync(gmail, token, request, cancel);
      QCOMPARE(result.status, status);
      QCOMPARE(result.body.state, BodyState::Unavailable);
      QVERIFY(result.body.plainText.isEmpty());
      QVERIFY(result.body.htmlText.isEmpty());
      QVERIFY(!result.diagnosticCode.contains("provider detail"));
    }
    g_object_unref(cancel);
  }

  void rejectsChangedIdentityScopeAndMalformedResults() {
    Fixture fixture;
    ImapPageRequest request;
    request.role = "inbox";
    const auto jmap = fixture.adapter("api.fastmail.com");
    fixture.unsafeRoute = true;
    QCOMPARE(jmap.sync(fastmail, token, request, nullptr, account).status,
             Status::MalformedResponse);
    QCOMPARE(fixture.urls.size(), 1);
    fixture.unsafeRoute = false;
    fixture.wrongAccount = true;
    QCOMPARE(jmap.sync(fastmail, token, request, nullptr, account).status,
             Status::MalformedResponse);
    QCOMPARE(fixture.urls.size(), 2);
    fixture.wrongAccount = false;
    fixture.loop = true;
    QCOMPARE(jmap.sync(fastmail, token, request, nullptr, account).status,
             Status::MalformedResponse);
    const auto google = fixture.adapter("gmail.googleapis.com");
    request.pageToken = "abc+/=";
    const auto repeated = google.sync(gmail, token, request);
    QCOMPARE(repeated.status, Status::MalformedResponse);
    QVERIFY(repeated.messages.isEmpty());
    request.pageToken.clear();
    fixture.wrongAccount = true;
    QCOMPARE(google.sync(gmail, token, request).status,
             Status::MalformedResponse);
    const auto microsoft = fixture.adapter("graph.microsoft.com");
    fixture.unsafeRoute = true;
    QCOMPARE(microsoft.sync(graph, token, request).status,
             Status::MalformedResponse);
    fixture.unsafeRoute = false;
    fixture.bodyProjection = true;
    QCOMPARE(microsoft.sync(graph, token, request).status,
             Status::MalformedResponse);
    request.pageToken = "https://unrelated.example.test/path";
    QCOMPARE(microsoft.sync(graph, token, request).status,
             Status::MalformedResponse);
    QVERIFY(fixture.validRequests);
  }

  void cancelledAndInvalidRequestsStayLocal() {
    Fixture fixture;
    const auto adapter = fixture.adapter("gmail.googleapis.com");
    ImapPageRequest request;
    auto *stop = g_cancellable_new();
    g_cancellable_cancel(stop);
    QCOMPARE(adapter.sync(gmail, token, request, stop).status,
             Status::Cancelled);
    g_object_unref(stop);
    QCOMPARE(adapter.sync(gmail, "wrong\nheader", request).status,
             Status::Invalid);
    QCOMPARE(adapter.sync("imap-smtp", token, request).status, Status::Invalid);
    QCOMPARE(adapter.sync(fastmail, token, request).status, Status::Invalid);
    request.maximumMessages = 0;
    QCOMPARE(adapter.sync(gmail, token, request).status, Status::Invalid);
    QVERIFY(fixture.urls.isEmpty());
  }

  void noPartialResultsOrProviderDiagnostics() {
    int calls = 0;
    ApiMailAdapter adapter([&](const auto &, const auto &) {
      switch (++calls) {
      case 1:
        return Reply{403, token};
      case 2:
        return Reply{200, QByteArray(4 * 1024 * 1024 + 1, 'x')};
      case 3:
        return Reply{302, {}};
      default:
        return Reply{200, "invalid"};
      }
    });
    for (auto status : {Status::AuthenticationRejected, Status::BoundsExceeded,
                        Status::ProtocolError, Status::MalformedResponse}) {
      const auto result = adapter.sync(gmail, token, {});
      QCOMPARE(result.status, status);
      QVERIFY(!result.diagnosticCode.contains(QString::fromLatin1(token)));
      QVERIFY(result.messages.isEmpty());
      QVERIFY(result.folders.isEmpty());
      QVERIFY(!result.selectedFolder);
    }
    QCOMPARE(calls, 4);
  }

  void boundedInventoryAndInFlightCancellation() {
    QJsonArray labels;
    for (int i = 0; i < 512; ++i)
      labels.append(QJsonObject{{"id", QString::number(i)}, {"name", "Alias"}});
    int calls = 0;
    auto *stop = g_cancellable_new();
    ApiMailAdapter adapter([&](const auto &, const auto &) {
      if (++calls == 3)
        g_cancellable_cancel(stop);
      return json({{"labels", labels}});
    });
    ImapPageRequest request;
    request.inventoryOnly = true;
    const auto inventory = adapter.sync(gmail, token, request, stop);
    QCOMPARE(inventory.status, Status::Ready);
    QCOMPARE(inventory.folders.size(), 512);
    labels.append(QJsonObject{{"id", "overflow"}, {"name", "Overflow"}});
    const auto exceeded = adapter.sync(gmail, token, request, stop);
    QCOMPARE(exceeded.status, Status::BoundsExceeded);
    QVERIFY(exceeded.folders.isEmpty());
    labels.removeLast();
    request.inventoryOnly = false;
    request.folderServerIdentity = "35";
    const auto cancelled = adapter.sync(gmail, token, request, stop);
    g_object_unref(stop);
    QCOMPARE(cancelled.status, Status::Cancelled);
    QVERIFY(cancelled.folders.isEmpty());
    QCOMPARE(calls, 3);
  }
};

QTEST_GUILESS_MAIN(ApiMailTest)
#include "emaild_api_mail_test.moc"
