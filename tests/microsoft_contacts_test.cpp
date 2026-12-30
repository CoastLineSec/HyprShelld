#include "accountsd/microsoft_contacts.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTest>
#include <QUrlQuery>

using namespace HyprShelld::Accounts::MicrosoftContacts;
namespace {
using Map = QVariantMap;
using Object = QJsonObject;
using Array = QJsonArray;
const QString root = "https://graph.microsoft.com/v1.0/me/";
const QString folder = "Team-B_1==";
const QString selected = root + "contactFolders/" + folder + "/contacts";
const QString endpoint = selected + "/delta";
const QString cursor = endpoint + "?$deltatoken=opaque%2Bvalue";
const QString itemId = "Immutable_1==";
const QString uuid = "ae126cf4-3cb9-4f1f-8ef3-97f9c2b727e1";
const QString etag = "W/\"first\"";
Object person(const QString &book = folder, const QString &id = itemId) {
  return {{"id", id},
          {"parentFolderId", book},
          {"changeKey", "version"},
          {"@odata.etag", etag},
          {"givenName", "Taylor"},
          {"surname", "Lee"},
          {"displayName", "Taylor L."},
          {"homeAddress", Object{{"street", "Road"}, {"city", "City"}}},
          {"emailAddresses", Array{Object{{"address", "taylor@example.test"},
                                          {"name", "Taylor"}}}},
          {"homePhones", Array{"111", "222"}},
          {"mobilePhone", "333"},
          {"birthday", "2000-02-29T00:00:00Z"},
          {"categories", Array{"Original"}}};
}
Reply response(Object object, int status = 200) {
  return {status, QJsonDocument(object).toJson(QJsonDocument::Compact)};
}
Reply page(const Array &items = {}, const QString &token = cursor) {
  return response({{"value", items}, {"@odata.deltaLink", token}});
}
const Reply empty = response({{"value", Array{}}});
struct Request {
  QByteArray method;
  QUrl url;
  Object body;
  QByteArray condition;
};
struct Mock {
  QList<Request> calls;
  QList<Reply> replies;
  std::atomic_bool stop = false;
  Map run(const QString &action, Map args = {}, bool writable = true) {
    args["action"] = action;
    if (!args.contains("book"))
      args["book"] = folder;
    args["writable"] = writable;
    return transfer(args, "user-1", stop,
                    [&](const auto &method, const auto &url, const auto &data,
                        const auto &tag) {
                      calls.append({method, url,
                                    QJsonDocument::fromJson(data).object(),
                                    tag});
                      return replies.isEmpty() ? Reply{} : replies.takeFirst();
                    });
  }
  Map record() {
    replies = {page({person()})};
    return run("pull").value("records").toList().value(0).toMap();
  }
};
} // namespace

class MicrosoftContactsTest final : public QObject {
  Q_OBJECT
private slots:
  void folderTree() {
    const Object parent{{"id", "A"}, {"displayName", "Parent"}};
    const Object child{
        {"id", folder}, {"displayName", "Child"}, {"parentFolderId", "A"}};
    Mock mock;
    const auto next = root + "contactfolders?$skiptoken=T";
    mock.replies = {response({{"value", Array{}}, {"@odata.nextLink", next}}),
                    response({{"value", Array{parent}}}),
                    response({{"value", Array{child}}}), empty};
    const auto result = mock.run("discover", {}, false);
    const auto books = result.value("books").toList();
    QCOMPARE(books.size(), 3);
    QCOMPARE(books.first().toMap().value("id").toString(), "default");
    QCOMPARE(books.last().toMap().value("label").toString(), "Parent / Child");
    QCOMPARE(books.last().toMap().value("id").toString(), folder);
    QVERIFY(!books.last().toMap().value("writable").toBool());
    QCOMPARE(mock.calls.size(), 4);
    QCOMPARE(mock.calls.at(1).url, QUrl(next));
    QCOMPARE(mock.calls.last().url.path(),
             "/v1.0/me/contactFolders/" + folder + "/childFolders");
    mock.replies = {response({{"value", Array{parent}}}),
                    response({{"value", Array{parent}}})};
    QVERIFY(!mock.run("discover").value("ok").toBool());
    mock.replies = {response({{"value", Array{parent}}}), {403, {}}};
    const auto denied = mock.run("discover");
    QCOMPARE(denied.value("code").toString(), "forbidden");
    QVERIFY(!denied.contains("books"));
    mock.replies = {
        response({{"value", Array{}},
                  {"@odata.nextLink", root + "people?$skiptoken=a"}})};
    QVERIFY(!mock.run("discover").value("ok").toBool());
  }

  void defaultFolder() {
    const Map book{{"book", "default"}};
    Mock mock;
    mock.replies = {empty, response({})};
    QVERIFY(!mock.run("pull", book).value("ok").toBool());
    mock.replies = {empty, empty};
    auto result = mock.run("pull", book);
    QVERIFY(result.value("ok").toBool());
    QCOMPARE(result.value("cursor").toString(), "default-empty");
    QCOMPARE(mock.calls.last().url.path(), "/v1.0/me/contacts");
    auto args = book;
    args["cursor"] = result.value("cursor");
    mock.replies = {
        response({{"value", Array{Object{{"parentFolderId", folder}}}}}),
        page({person()})};
    result = mock.run("pull", args);
    QCOMPARE(result.value("cursor").toString(), cursor);
    QCOMPARE(result.value("records").toList().size(), 1);
    QCOMPARE(mock.calls.last().url.path(), QUrl(endpoint).path());
    args["cursor"] = QString(cursor).replace(folder, "OldParent");
    mock.replies = {
        response({{"value", Array{Object{{"parentFolderId", folder}}}}}),
        page({person()})};
    result = mock.run("pull", args);
    QVERIFY(result.value("ok").toBool());
    QVERIFY(!result.contains("delta"));
    QCOMPARE(mock.calls.last().url.path(), QUrl(endpoint).path());
    QVERIFY(!QUrlQuery(mock.calls.last().url).hasQueryItem("$deltatoken"));
    args["remote"] = uuid + ".vcf";
    args["card"] = Map{{"firstName", "Taylor"}};
    mock.replies = {response(person(), 201)};
    result = mock.run("put", args);
    QCOMPARE(result.value("remote").toString(), itemId);
    QCOMPARE(mock.calls.last().url.path(), "/v1.0/me/contacts");
    QCOMPARE(mock.calls.last().method, "POST");
    auto row = result.value("record").toMap();
    row["book"] = "default";
    mock.replies = {
        response({{"value", Array{Object{{"parentFolderId", "Other"}}}}})};
    QCOMPARE(mock.run("delete", row).value("code").toString(), "conflict");
    QCOMPARE(mock.calls.last().method, "GET");
    mock.replies = {
        response({{"value", Array{Object{{"parentFolderId", folder}}}}}),
        response(person()),
        {204, {}}};
    QVERIFY(mock.run("delete", row).value("ok").toBool());
    QCOMPARE(mock.calls.last().url, QUrl(selected + "/" + itemId));
  }

  void scope() {
    Mock mock;
    for (const auto &id : {"", "..", "A/contacts", "A%2fb", "user?", "user#",
                           "../other", "A\n"}) {
      QVERIFY(!validFolder(id));
      QVERIFY(!mock.run("pull", {{"book", id}}).value("ok").toBool());
    }
    for (const auto &link :
         QStringList{QString(cursor).replace("graph.microsoft.com",
                                             "graph.microsoft.com.other.test"),
                     QString(cursor).replace("https:", "http:"),
                     QString(cursor).replace("graph.", "evil@graph."),
                     QString(cursor).replace("graph.microsoft.com",
                                             "graph.microsoft.com:444"),
                     QString(cursor).replace(folder, "Other"),
                     QString(cursor).replace(folder, folder.toLower()),
                     cursor + "#other", cursor + "&$expand=photo",
                     cursor + "&$deltatoken=second",
                     root + "contacts/delta?$deltatoken=A",
                     endpoint + "?$skiptoken=wrong"}) {
      const auto result = mock.run("pull", {{"cursor", link}});
      QVERIFY(!result.value("ok").toBool());
      QVERIFY(mock.calls.isEmpty());
    }
    for (const auto &op : {"put", "delete"})
      QCOMPARE(mock.run(op, {}, false).value("code").toString(), "forbidden");
    mock.stop = true;
    QVERIFY(!mock.run("pull").value("ok").toBool());
    QVERIFY(mock.calls.isEmpty());
  }

  void changeTracking() {
    Mock mock;
    const auto next = endpoint + "?$skiptoken=more";
    const auto initial =
        response({{"value", Array{person()}}, {"@odata.nextLink", next}});
    mock.replies = {initial, page({person(folder, "second")})};
    auto full = mock.run("pull");
    QCOMPARE(full.value("records").toList().size(), 2);
    QCOMPARE(mock.calls.last().url, QUrl(next));
    const Object gone{{"id", itemId},
                      {"@removed", Object{{"reason", "changed"}}}};
    auto revision = person();
    revision["givenName"] = "Updated";
    mock.replies = {initial, page({revision})};
    full = mock.run("pull");
    QCOMPARE(full.value("records").toList().size(), 1);
    QCOMPARE(full.value("records")
                 .toList()
                 .first()
                 .toMap()
                 .value("card")
                 .toMap()
                 .value("firstName")
                 .toString(),
             "Updated");
    mock.replies = {initial, page({gone})};
    full = mock.run("pull");
    QVERIFY(full.value("ok").toBool());
    QVERIFY(full.value("records").toList().isEmpty());
    QVERIFY(!full.contains("removed"));
    mock.replies = {page({person(), gone, person(folder, "other")})};
    const auto delta = mock.run("pull", {{"cursor", cursor}});
    QCOMPARE(mock.calls.last().url, QUrl(cursor));
    QVERIFY(delta.value("delta").toBool());
    QCOMPARE(delta.value("removed").toStringList(), QStringList{itemId});
    QCOMPARE(delta.value("records").toList().size(), 1);
    mock.replies = {{410, {}}, page({person()})};
    full = mock.run("pull", {{"cursor", cursor}});
    QVERIFY(full.value("ok").toBool());
    QVERIFY(!full.contains("delta"));
    QVERIFY(!QUrlQuery(mock.calls.last().url).hasQueryItem("$deltatoken"));
    for (const auto &bad : QList<Reply>{
             initial,
             {503, {}},
             response({}),
             page({person("other")}),
             page({Object{{"id", itemId}, {"@removed", Object{}}}}),
             page({}, root + "contacts/delta?$deltatoken=x"),
             response({{"value", Array{}},
                       {"@odata.nextLink", root + "people?$skiptoken=x"}})}) {
      mock.replies = {initial, bad};
      const auto incomplete = mock.run("pull");
      QVERIFY(!incomplete.value("ok").toBool());
      QVERIFY(!incomplete.contains("records"));
      QVERIFY(!incomplete.contains("cursor"));
    }
  }

  void overLimitBookStaysRejectedAfterProjection() {
    Mock mock;
    auto first = person(), second = person(folder, "other");
    first["opaque"] = second["opaque"] = QString(8 * 1024 * 1024, QChar(u'x'));
    mock.replies = {response({{"value", Array{first}},
                              {"@odata.nextLink", endpoint + "?$skiptoken=more"}}),
                    page({second})};
    const auto result = mock.run("pull");
    QCOMPARE(result.value("code").toString(), "too-large");
    QVERIFY(!result.contains("records"));
    QVERIFY(!result.contains("cursor"));
  }

  void partialImportCannotAuthorizeWrites() {
    Mock mock;
    auto large = person();
    large["personalNotes"] = QString(129 * 1024, QChar(u'x'));
    mock.replies = {page({large, person(folder, "other")})};
    const auto result = mock.run("pull", {{"cursor", cursor}});
    QVERIFY(result.value("ok").toBool());
    QVERIFY(result.value("delta").toBool());
    QVERIFY(result.value("removed").toList().isEmpty());
    const auto rows = result.value("records").toList();
    QCOMPARE(rows.size(), 2);
    QVERIFY(rows.last().toMap().contains("raw"));
    auto record = rows.first().toMap();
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

  void conditionalWrites() {
    Mock mock;
    auto row = mock.record();
    auto card = row.value("card").toMap();
    QCOMPARE(card.value("phones").toList().size(), 3);
    QCOMPARE(card.value("addresses")
                 .toList()
                 .first()
                 .toMap()
                 .value("value")
                 .toString(),
             "Road\nCity");
    QCOMPARE(card.value("details")
                 .toList()
                 .first()
                 .toMap()
                 .value("value")
                 .toString(),
             "2000-02-29");
    card["notes"] = "Changed";
    card["privateNote"] = "secret";
    card["favorite"] = true;
    row["card"] = card;
    auto saved = person();
    saved["changeKey"] = "new-version";
    saved["@odata.etag"] = "W/\"second\"";
    saved["personalNotes"] = "Changed";
    mock.replies = {response(person()), response(saved)};
    const auto updated = mock.run("put", row);
    QCOMPARE(updated.value("record").toMap().value("etag").toString(),
             "W/\"second\"");
    const auto patch = mock.calls.last();
    QCOMPARE(patch.method, "PATCH");
    QCOMPARE(patch.url, QUrl(selected + "/" + itemId));
    QCOMPARE(patch.condition, etag.toLatin1());
    QCOMPARE(patch.body, Object({{"displayName", "Taylor L."},
                                 {"personalNotes", "Changed"}}));
    auto stale = person();
    stale["changeKey"] = "other";
    for (const auto &other : {stale, person("Other"), saved}) {
      mock.replies = {response(other)};
      QCOMPARE(mock.run("delete", row).value("code").toString(), "conflict");
      QCOMPARE(mock.calls.last().method, "GET");
    }
    mock.replies = {response(person()), {412, {}}};
    QCOMPARE(mock.run("put", row).value("code").toString(), "conflict");
    mock.replies = {response(person()), {204, {}}};
    QVERIFY(mock.run("delete", row).value("ok").toBool());
    QCOMPARE(mock.calls.last().method, "DELETE");
    QCOMPARE(mock.calls.last().condition, etag.toLatin1());
    row["book"] = "Other";
    const auto count = mock.calls.size();
    QVERIFY(!mock.run("delete", row).value("ok").toBool());
    QCOMPARE(mock.calls.size(), count);
  }

  void createAndLimits() {
    Mock mock;
    Map card{{"lastName", "Taylor"},
             {"phones", QVariantList{Map{{"value", "203"}}}}};
    Map args{{"remote", uuid + ".vcf"}, {"card", card}};
    mock.replies = {{502, {}}};
    QCOMPARE(mock.run("put", args).value("code").toString(), "uncertain");
    QCOMPARE(mock.calls.size(), 1);
    QCOMPARE(mock.calls.last().method, "POST");
    QCOMPARE(mock.calls.last().body.value("mobilePhone").toString(), "203");
    card["phones"] = QVariantList{Map{{"label", "Fax"}, {"value", "123"}}};
    args["card"] = card;
    QCOMPARE(mock.run("put", args).value("code").toString(), "unsupported");
    args["remote"] = "x";
    QCOMPARE(mock.run("put", args).value("code").toString(), "invalid");
    QCOMPARE(mock.calls.size(), 1);
  }
};
QTEST_GUILESS_MAIN(MicrosoftContactsTest)
#include "microsoft_contacts_test.moc"
