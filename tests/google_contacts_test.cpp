#include "accountsd/google_contacts.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTest>
#include <QUrlQuery>

using namespace HyprShelld::Accounts::GoogleContacts;
namespace {
using Map = QVariantMap;
using Object = QJsonObject;
using Array = QJsonArray;
const QString uid = "df7e6835-a8c2-499f-957c-a5c772a66de9";
const QString team = "contactGroups/team";
const QString my = "contactGroups/myContacts";
const Object label{{"resourceName", team},
                   {"name", "Team"},
                   {"groupType", "USER_CONTACT_GROUP"}};
Object membership(const QString &id) {
  return {{"contactGroupMembership", Object{{"contactGroupResourceName", id}}}};
}
Object person(const QString &id = "1", const QString &etag = "v1") {
  const Object source{{"type", "CONTACT"}, {"id", id}, {"etag", etag}};
  return {
      {"resourceName", "people/c" + id},
      {"metadata", Object{{"sources", Array{source}}}},
      {"names", Array{Object{{"givenName", "Sam"},
                             {"familyName", "Example"},
                             {"phoneticFamilyName", "Example"}}}},
      {"emailAddresses",
       Array{Object{{"value", "sam@example.test"}, {"type", "Studio"}}}},
      {"addresses",
       Array{Object{{"formattedValue", "Road\nCity"}, {"city", "City"}}}},
      {"birthdays", Array{Object{{"date", Object{{"day", 29}, {"month", 2}}}}}},
      {"memberships", Array{membership(my), membership(team)}}};
}
Reply response(const Object &obj, int status = 200) {
  return {status, QJsonDocument(obj).toJson(QJsonDocument::Compact)};
}
const Reply groups =
    response({{"contactGroups",
               Array{label, Object{{"resourceName", my},
                                   {"groupType", "SYSTEM_CONTACT_GROUP"}}}}});
Reply page(const Object &item) {
  return response({{"connections", Array{item}}, {"nextSyncToken", "sync"}});
}
struct Request {
  QByteArray method;
  QUrl url;
  Object body;
  QString query(const QString &key) const {
    return QUrlQuery(url).queryItemValue(key, QUrl::FullyDecoded);
  }
};
struct Mock {
  QList<Reply> replies;
  QList<Request> calls;
  std::atomic_bool cancelled = false;
  Map run(QString action, Map args = {}, bool write = true) {
    args["action"] = action;
    args["book"] = "contacts";
    args["writable"] = write;
    return transfer(
        args, "1000001", cancelled,
        [&](const auto &method, const auto &url, const auto &body) {
          calls.append({method, url, QJsonDocument::fromJson(body).object()});
          return replies.isEmpty() ? Reply{} : replies.takeFirst();
        });
  }
  Map record() {
    replies = {groups, page(person())};
    return run("pull").value("records").toList().value(0).toMap();
  }
};
} // namespace

class GoogleContactsTest final : public QObject {
  Q_OBJECT
private slots:
  void scopedDiscovery() {
    Mock mock;
    mock.replies = {response({})};
    const auto result = mock.run("discover", {}, false);
    QVERIFY(result.value("ok").toBool());
    QVERIFY(!result.value("books")
                 .toList()
                 .first()
                 .toMap()
                 .value("writable")
                 .toBool());
    QVERIFY(!result.contains("records"));
    QCOMPARE(mock.calls.first().query("personFields"), "metadata");
    QCOMPARE(mock.calls.first().query("sources"), "READ_SOURCE_TYPE_CONTACT");
    QCOMPARE(mock.calls.first().url.path(), "/v1/people/me/connections");
    for (const auto &op : {"put", "delete", "createGroup"})
      QCOMPARE(mock.run(op, {}, false).value("code").toString(), "forbidden");
    QCOMPARE(mock.calls.size(), 1);
    mock.replies = {{401, {}}, {403, {}}, {302, {}}, {429, {}}};
    for (const auto &error :
         {"unauthorized", "forbidden", "incomplete", "offline"})
      QCOMPARE(mock.run("discover").value("code").toString(), error);
    mock.cancelled = true;
    QVERIFY(!mock.run("pull").value("ok").toBool());
    QCOMPARE(mock.calls.size(), 5);
  }

  void paginationAndDelta() {
    Mock mock;
    const auto token = QStringLiteral("abc+/= &%#");
    mock.replies = {response({{"nextPageToken", "next"}}), groups,
                    response({{"connections", Array{person()}},
                              {"totalItems", 2},
                              {"nextPageToken", token}}),
                    page(person("2"))};
    const auto full = mock.run("pull");
    QVERIFY(full.value("ok").toBool());
    QCOMPARE(full.value("groups").toList().size(), 1);
    QCOMPARE(full.value("records").toList().size(), 2);
    QCOMPARE(mock.calls.last().query("pageToken"), token);
    QCOMPARE(mock.calls.last().query("requestSyncToken"), "true");
    QVERIFY(!mock.calls.last().query("personFields").contains("photos"));
    QCOMPARE(mock.calls.last().query("sources"), "READ_SOURCE_TYPE_CONTACT");
    for (const auto &request : std::as_const(mock.calls)) {
      QCOMPARE(request.url.host(), "people.googleapis.com");
      QCOMPARE(request.url.scheme(), "https");
      QCOMPARE(request.method, "GET");
    }
    const auto row = full.value("records").toList().first().toMap();
    QCOMPARE(row.value("groups").toStringList(), QStringList{team});
    QCOMPARE(row.value("etag").toString(), "v1");
    const auto card = row.value("card").toMap();
    QCOMPARE(card.value("firstName").toString(), "Sam");
    QCOMPARE(card.value("details")
                 .toList()
                 .first()
                 .toMap()
                 .value("value")
                 .toString(),
             "--02-29");
    QCOMPARE(
        card.value("emails").toList().first().toMap().value("label").toString(),
        "Studio");
    const Object gone{{"resourceName", "people/c2"},
                      {"metadata", Object{{"deleted", true}}}};
    auto moved = person("3");
    auto metadata = moved["metadata"].toObject();
    metadata["previousResourceNames"] = Array{"people/c1"};
    moved["metadata"] = metadata;
    mock.replies = {groups, response({{"connections", Array{gone, moved}},
                                      {"nextSyncToken", "updated"}})};
    const auto delta = mock.run("pull", {{"cursor", token}});
    QVERIFY(delta.value("delta").toBool());
    QCOMPARE(delta.value("cursor").toString(), "updated");
    auto removed = delta.value("removed").toStringList();
    removed.sort();
    QCOMPARE(removed, QStringList({"people/c1", "people/c2"}));
    QCOMPARE(mock.calls.last().query("syncToken"), token);
    QCOMPARE(delta.value("records").toList().size(), 1);
    QCOMPARE(delta.value("records").toList().first().toMap()
                 .value("previous").toStringList(), QStringList{"people/c1"});
  }

  void expiryAndIncomplete() {
    Mock mock;
    const Object error{
        {"details", Array{Object{{"reason", "EXPIRED_SYNC_TOKEN"}}}}};
    mock.replies = {groups, response({{"error", error}}, 400), page(person())};
    const auto full = mock.run("pull", {{"cursor", "expired"}});
    QVERIFY(full.value("ok").toBool());
    QVERIFY(!full.contains("delta"));
    QCOMPARE(mock.calls.at(1).query("syncToken"), "expired");
    QVERIFY(!QUrlQuery(mock.calls.last().url).hasQueryItem("syncToken"));
    auto profile = person();
    profile["metadata"] = Object{
        {"sources",
         Array{Object{{"type", "PROFILE"}, {"id", "1"}, {"etag", "e"}}}}};
    const auto pending =
        response({{"connections", Array{person()}}, {"nextPageToken", "next"}});
    for (const auto &reply :
         QList<Reply>{pending,
                      page(profile),
                      page(person()),
                      {503, {}},
                      {200, R"({"nextSyncToken":"a","nextSyncToken":"b"})"},
                      response({{"totalItems", 2}, {"nextSyncToken", "new"}}),
                      response({})}) {
      mock.replies = {groups, pending, reply};
      const auto result = mock.run("pull");
      QVERIFY(!result.value("ok").toBool());
      QVERIFY(!result.contains("cursor"));
      QVERIFY(!result.contains("records"));
    }
  }

  void overLimitBookStaysRejectedAfterProjection() {
    Mock mock;
    auto first = person("1"), second = person("2");
    first["opaque"] = second["opaque"] = QString(8 * 1024 * 1024, QChar(u'x'));
    mock.replies = {groups, response({{"connections", Array{first}},
                                      {"nextPageToken", "more"}}),
                    page(second)};
    const auto result = mock.run("pull");
    QCOMPARE(result.value("code").toString(), "too-large");
    QVERIFY(!result.contains("records"));
    QVERIFY(!result.contains("cursor"));
  }

  void partialImportCannotAuthorizeWrites() {
    Mock mock;
    auto large = person("1");
    auto metadata = large["metadata"].toObject();
    metadata["previousResourceNames"] = Array{"people/old"};
    large["metadata"] = metadata;
    large["biographies"] = Array{Object{{"value", QString(129 * 1024, QChar(u'x'))}}};
    mock.replies = {groups, response({{"connections", Array{large, person("2")}},
                                     {"nextSyncToken", "new"}})};
    const auto result = mock.run("pull", {{"cursor", "old"}});
    QVERIFY(result.value("ok").toBool());
    QVERIFY(result.value("delta").toBool());
    QCOMPARE(result.value("removed").toStringList(), QStringList{"people/old"});
    const auto rows = result.value("records").toList();
    QCOMPARE(rows.size(), 2);
    QVERIFY(rows.last().toMap().contains("raw"));
    auto record = rows.first().toMap();
    QCOMPARE(record.value("previous").toStringList(), QStringList{"people/old"});
    QVERIFY(record.value("incomplete").toBool());
    QVERIFY(!record.contains("raw"));
    QVERIFY(!record.value("etag").toString().isEmpty());
    auto card = record.value("card").toMap();
    QVERIFY(!card.value("firstName").toString().isEmpty());
    card["jobTitle"] = "Updated";
    record["card"] = card;
    const auto before = mock.calls.size();
    QVERIFY(!mock.run("put", record).value("ok").toBool());
    QVERIFY(!mock.run("delete", record).value("ok").toBool());
    QCOMPARE(mock.calls.size(), before);
  }

  void updateContact() {
    Mock mock;
    auto row = mock.record();
    auto card = row.value("card").toMap();
    card["notes"] = "Edited";
    card["privateNote"] = "secret";
    card["lists"] = QStringList{"secret"};
    card["groups"] = QStringList{team};
    row["card"] = card;
    auto saved = person("1", "v2");
    saved["biographies"] = Array{Object{{"value", "Edited"}}};
    mock.replies = {groups, response(saved)};
    const auto result = mock.run("put", row);
    QVERIFY(result.value("ok").toBool());
    QCOMPARE(result.value("record").toMap().value("etag").toString(), "v2");
    const auto patch = mock.calls.last();
    QCOMPARE(patch.method, "PATCH");
    QCOMPARE(patch.url.path(), "/v1/people/c1:updateContact");
    QCOMPARE(patch.query("updatePersonFields"), "biographies");
    QVERIFY(!patch.body.contains("addresses"));
    QVERIFY(!QJsonDocument(patch.body).toJson().contains("secret"));
    QCOMPARE(patch.body["metadata"]["sources"][0]["etag"].toString(), "v1");
    card["groups"] = QStringList{};
    row["card"] = card;
    mock.replies = {
        groups,
        response({{"error", Object{{"status", "FAILED_PRECONDITION"}}}}, 400)};
    QCOMPARE(mock.run("put", row).value("code").toString(), "conflict");
    QCOMPARE(mock.calls.last().body.value("memberships").toArray(),
             Array{membership(my)});
    card["groups"] = QStringList{my};
    row["card"] = card;
    mock.replies = {groups};
    QCOMPARE(mock.run("put", row).value("code").toString(), "forbidden");
    QCOMPARE(mock.calls.last().method, "GET");
    card["photo"] = "not supported";
    row["card"] = card;
    QCOMPARE(mock.run("put", row).value("code").toString(), "unsupported");
    row["remote"] = "people/../me";
    QCOMPARE(mock.run("delete", row).value("code").toString(), "invalid");
  }

  void unstructuredNamesAndNestedFields() {
    Mock mock;
    auto raw = person();
    raw["names"] = Array{Object{{"unstructuredName", "Morgan Lee"},
                                {"phoneticGivenName", "Morgan"}}};
    raw["memberships"] = Array{};
    mock.replies = {groups, page(raw)};
    auto row = mock.run("pull").value("records").toList().value(0).toMap();
    auto card = row.value("card").toMap();
    QCOMPARE(card.value("firstName").toString(), "Morgan Lee");
    auto details = card.value("details").toList();
    details.append(Map{{"type", "suffix"}, {"value", "Jr."}, {"label", ""}});
    card["details"] = details;
    card["addresses"] =
        QVariantList{Map{{"label", "Home"}, {"value", "Road\nCity"}}};
    row["card"] = card;
    mock.replies = {response(raw)};
    QVERIFY(mock.run("put", row).value("ok").toBool());
    const auto patch = mock.calls.last().body;
    QCOMPARE(patch["names"][0]["givenName"].toString(), "Morgan Lee");
    QCOMPARE(patch["names"][0]["honorificSuffix"].toString(), "Jr.");
    QCOMPARE(patch["names"][0]["phoneticGivenName"].toString(), "Morgan");
    QCOMPARE(patch["addresses"][0]["city"].toString(), "City");
  }

  void createAndDelete() {
    Mock mock;
    const Map args{{"remote", uid + ".vcf"},
                   {"card", Map{{"firstName", "Sam"}}}};
    mock.replies = {{503, {}}};
    QCOMPARE(mock.run("put", args).value("code").toString(), "uncertain");
    QCOMPARE(mock.calls.size(), 1);
    const auto write = mock.calls.first();
    QCOMPARE(write.method, "POST");
    QCOMPARE(write.url.path(), "/v1/people:createContact");
    QCOMPARE(write.body["clientData"][0]["value"].toString(), uid);
    auto saved = person();
    saved["clientData"] = write.body["clientData"];
    mock.replies = {response(saved)};
    const auto created = mock.run("put", args);
    QCOMPARE(created.value("remote").toString(), "people/c1");
    const auto row = created.value("record").toMap();
    QCOMPARE(row.value("uid").toString(), uid);
    mock.replies = {response(person("1", "v2"))};
    QCOMPARE(mock.run("delete", row).value("code").toString(), "conflict");
    QCOMPARE(mock.calls.last().method, "GET");
    mock.replies = {response(saved), response({})};
    QVERIFY(mock.run("delete", row).value("ok").toBool());
    QCOMPARE(mock.calls.last().method, "DELETE");
    QCOMPARE(mock.calls.last().url.path(), "/v1/people/c1:deleteContact");
    mock.replies = {response(label)};
    const auto group =
        mock.run("createGroup", {{"operation", uid}, {"label", "Team"}});
    QCOMPARE(group.value("remote").toString(), team);
    QCOMPARE(mock.calls.last().url.path(), "/v1/contactGroups");
    QCOMPARE(mock.calls.last()
                 .body.value("contactGroup")
                 .toObject()
                 .value("name")
                 .toString(),
             "Team");
  }
};
QTEST_GUILESS_MAIN(GoogleContactsTest)
#include "google_contacts_test.moc"
