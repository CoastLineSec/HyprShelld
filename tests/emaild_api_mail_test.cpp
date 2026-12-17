#include <gio/gio.h>

#include "emaild/api_mail_adapter.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTest>
#include <QUrlQuery>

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

Reply json(const QJsonObject &object) {
  return {200, QJsonDocument(object).toJson(QJsonDocument::Compact)};
}

struct Fixture {
  QList<QUrl> urls;
  QList<QJsonArray> methods;
  bool validRequests = true;
  bool unsafeRoute = false;
  bool wrongAccount = false;
  bool loop = false;
  bool missing = false;
  bool nested = false;
  bool bodyProjection = false;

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
      if (host == u"gmail.googleapis.com")
        return google(url);
      if (host == u"graph.microsoft.com")
        return microsoft(url);
      return jmap(url, body);
    });
  }

  Reply google(const QUrl &url) {
    const auto path = url.path();
    if (path == u"/gmail/v1/users/me/labels")
      return json(
          {{"labels",
            QJsonArray{QJsonObject{{"id", "INBOX"}, {"name", "Inbox"}},
                       QJsonObject{{"id", "SENT"}, {"name", "Sent"}},
                       QJsonObject{{"id", "TRASH"}, {"name", "Trash"}},
                       QJsonObject{{"id", "Label_7"},
                                   {"name", "Aliases/work@example.test"}}}}});
    if (path == u"/gmail/v1/users/me/messages") {
      const auto next = QUrlQuery(url).queryItemValue("pageToken");
      if (next.isEmpty() || loop)
        return json({{"messages", QJsonArray{QJsonObject{{"id", "abc"}}}},
                     {"nextPageToken", "abc+/="}});
      return json({{"resultSizeEstimate", 0}});
    }
    if (path == u"/gmail/v1/users/me/messages/abc") {
      const QUrlQuery query(url);
      if (query.queryItemValue("format") != "metadata" ||
          query.queryItemValue("fields").contains("body") ||
          query.allQueryItemValues("metadataHeaders").contains("Bcc"))
        validRequests = false;
      const QJsonArray headers{
          QJsonObject{{"name", "Subject"},
                      {"value", "=?UTF-8?Q?Email_=E2=9C=93?="}},
          QJsonObject{{"name", "FROM"}, {"value", "Team <news@example.test>"}},
          QJsonObject{{"name", "To"}, {"value", "work@example.test"}},
          QJsonObject{{"name", "Cc"}, {"value", "friend@example.test"}},
          QJsonObject{{"name", "Bcc"}, {"value", "private@example.test"}},
          QJsonObject{{"name", "Message-ID"}, {"value", "<id@example.test>"}}};
      return json({{"id", wrongAccount ? "def" : "abc"},
                   {"labelIds", QJsonArray{"INBOX", "Label_7", "STARRED",
                                           "UNREAD", "TRASH"}},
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
      return json(
          {{"accounts",
            QJsonObject{
                {account, QJsonObject{{"isPersonal", true},
                                      {"accountCapabilities",
                                       QJsonObject{{scope, QJsonObject{}}}}}}}},
           {"primaryAccounts",
            QJsonObject{{scope, wrongAccount ? "other" : "personal"}}},
           {"apiUrl", unsafeRoute ? "https://unrelated.example.test/jmap/api/"
                                  : "https://api.fastmail.com/jmap/api/"}});
    }
    if (url.path() != u"/jmap/api/" || body.isEmpty())
      validRequests = false;
    const auto request = QJsonDocument::fromJson(body).object();
    const auto call = request[u"methodCalls"][0].toArray();
    methods.append(call);
    if (call.size() != 3 || call.at(1)[u"accountId"] != account ||
        body.contains("body") || body.contains("bcc") ||
        body.contains("attachments") ||
        request[u"methodCalls"].toArray().size() != 1)
      validRequests = false;
    const auto method = call.at(0).toString();
    QJsonObject result{{"accountId", account}};
    if (method == u"Mailbox/get") {
      const QJsonObject read{{"mayReadItems", true}};
      QJsonArray boxes{
          QJsonObject{{"id", "primary"},
                      {"name", "Inbox"},
                      {"role", "inbox"},
                      {"myRights", read}},
          QJsonObject{
              {"id", "parent"},
              {"name", "Aliases"},
              {"role", QJsonValue::Null},
              {"myRights", QJsonObject{{"mayReadItems", false}}},
              {"parentId", loop ? "parent" : QJsonValue(QJsonValue::Null)}},
          QJsonObject{{"id", "sent-folder"},
                      {"name", "Outgoing"},
                      {"role", "sent"},
                      {"myRights", read}},
          QJsonObject{{"id", "trash-folder"},
                      {"name", "Deleted"},
                      {"role", "trash"},
                      {"myRights", read}}};
      if (!missing)
        boxes.append(QJsonObject{{"id", "alias"},
                                 {"name", "work@example.test"},
                                 {"parentId", "parent"},
                                 {"isSubscribed", false},
                                 {"myRights", read},
                                 {"totalEmails", 2},
                                 {"unreadEmails", 1}});
      result["list"] = boxes;
      result["notFound"] = QJsonArray{};
    } else if (method == u"Email/query") {
      const bool older = call.at(1)[u"anchor"] == "mail1";
      result["ids"] = QJsonArray{older ? "mail2" : "mail1"};
      result["position"] = older ? 1 : 0;
      result["total"] = 2;
    } else if (method == u"Email/get") {
      result["list"] = QJsonArray{QJsonObject{
          {"id", call.at(1)[u"ids"][0]},
          {"mailboxIds", QJsonObject{{"alias", true}, {"primary", true}}},
          {"subject", "A message"},
          {"messageId", QJsonArray{"id@example.test"}},
          {"receivedAt", "2026-12-05T08:00:01Z"},
          {"size", 420},
          {"keywords", QJsonObject{{"$flagged", true}, {"$seen", true}}},
          {"from", QJsonArray{QJsonObject{{"email", "person@example.test"},
                                          {"name", "Person"}}}},
          {"to", QJsonArray{QJsonObject{{"email", "work@example.test"}}}},
          {"cc", QJsonArray{QJsonObject{{"email", "friend@example.test"}}}},
          {"bcc", QJsonArray{QJsonObject{{"email", "private@example.test"}}}}}};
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
                                QJsonObject{{"id", "deleteditems-id"},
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
        query.queryItemValue("$select").contains("bcc"))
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
        {{"value", QJsonArray{QJsonObject{
                       {"id", "one"},
                       {"subject", "Graph"},
                       {"isRead", true},
                       {"receivedDateTime", "2026-12-05T08:00:01Z"},
                       {"from", recipient},
                       {"toRecipients", QJsonArray{recipient}},
                       {"flag", QJsonObject{{"flagStatus", "flagged"}}}}}},
         {"@odata.nextLink", next.toString(QUrl::FullyEncoded)}});
  }
};

} // namespace

class ApiMailTest final : public QObject {
  Q_OBJECT
private slots:
  void allGmailLabelsAndHeaderOnlyPaging() {
    Fixture fixture;
    const auto adapter = fixture.adapter("gmail.googleapis.com");
    ImapPageRequest request;
    request.role = "inbox";
    const auto result = adapter.sync(gmail, token, request);
    QCOMPARE(result.status, Status::Ready);
    QCOMPARE(result.folders.size(), 4);
    QCOMPARE(result.messages.size(), 1);
    QVERIFY(result.selectedFolder);
    QCOMPARE(result.selectedFolder->serverIdentity, "INBOX");
    const auto message = result.messages.first();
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

  void graphLocalizedSpecialRolesAndPaging() {
    Fixture fixture;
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
    QVERIFY(fixture.validRequests);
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
