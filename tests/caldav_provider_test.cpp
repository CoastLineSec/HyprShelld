#include "accountsd/caldav_provider.h"

#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QQueue>
#include <QSignalSpy>
#include <QSslConfiguration>
#include <QSslSocket>
#include <QTest>
#include <QTimer>

#include <cstring>

using namespace HyprShelld;

namespace {

const QString server = QStringLiteral("https://dav.example.test");
const QString user = QStringLiteral("person@example.test");
const QString password = QStringLiteral("synthetic-app-password");

struct Reply final {
  Reply(int statusValue = 207, QByteArray bodyValue = {}, QUrl redirectValue = {},
        QNetworkReply::NetworkError errorValue = QNetworkReply::NoError,
        bool stalledValue = false)
      : status(statusValue), body(std::move(bodyValue)), redirect(std::move(redirectValue)),
        error(errorValue), stalled(stalledValue) {}

  int status = 207;
  QByteArray body;
  QUrl redirect;
  QNetworkReply::NetworkError error = QNetworkReply::NoError;
  bool stalled = false;
};

class FakeReply final : public QNetworkReply {
public:
  FakeReply(const QNetworkRequest &request, QNetworkAccessManager::Operation operation,
            Reply response, QObject *parent)
      : QNetworkReply(parent), body_(std::move(response.body)) {
    setRequest(request);
    setUrl(request.url());
    setOperation(operation);
    setAttribute(QNetworkRequest::HttpStatusCodeAttribute, response.status);
    if (!response.redirect.isEmpty())
      setAttribute(QNetworkRequest::RedirectionTargetAttribute, response.redirect);
    if (response.error != NoError)
      setError(response.error, QStringLiteral("synthetic private diagnostic"));
    open(QIODevice::ReadOnly | QIODevice::Unbuffered);
    if (!response.stalled)
      QTimer::singleShot(0, this, [this] {
        if (isFinished())
          return;
        available_ = true;
        emit readyRead();
        if (!isFinished()) {
          setFinished(true);
          emit finished();
        }
      });
  }

  void abort() override {
    if (isFinished())
      return;
    setError(OperationCanceledError, QStringLiteral("cancelled"));
    setFinished(true);
    emit finished();
  }

  qint64 bytesAvailable() const override {
    return (available_ ? body_.size() - offset_ : 0) + QIODevice::bytesAvailable();
  }

protected:
  qint64 readData(char *destination, qint64 maximum) override {
    if (!available_)
      return 0;
    const qint64 count = qMin(maximum, body_.size() - offset_);
    if (count <= 0)
      return -1;
    std::memcpy(destination, body_.constData() + offset_, size_t(count));
    offset_ += count;
    return count;
  }

private:
  QByteArray body_;
  qint64 offset_ = 0;
  bool available_ = false;
};

class FakeNetwork final : public QNetworkAccessManager {
public:
  struct Request final {
    Operation operation;
    QNetworkRequest request;
    QByteArray body;
  };
  QQueue<Reply> replies;
  QList<Request> requests;
  QPointer<FakeReply> lastReply;

protected:
  QNetworkReply *createRequest(Operation operation, const QNetworkRequest &request,
                               QIODevice *outgoing) override {
    requests.push_back({operation, request, outgoing ? outgoing->readAll() : QByteArray{}});
    Reply response;
    if (replies.isEmpty()) {
      response.status = 0;
      response.error = QNetworkReply::UnknownNetworkError;
    } else {
      response = replies.dequeue();
    }
    lastReply = new FakeReply(request, operation, std::move(response), this);
    return lastReply;
  }
};

QByteArray multi(const QByteArray &contents) {
  return "<d:multistatus xmlns:d=\"DAV:\" xmlns:c=\"urn:ietf:params:xml:ns:caldav\">" + contents + "</d:multistatus>";
}

QByteArray propstat(const QByteArray &properties, int status = 200) {
  return "<d:propstat><d:prop>" + properties + "</d:prop><d:status>HTTP/1.1 " +
         QByteArray::number(status) + " Status</d:status></d:propstat>";
}

QByteArray response(const QByteArray &href, const QByteArray &properties, int status = 200) {
  return "<d:response><d:href>" + href + "</d:href>" + propstat(properties, status) + "</d:response>";
}

QByteArray principal(const QByteArray &requestHref = "/", const QByteArray &principalHref = "/principals/person/") {
  return multi(response(requestHref, "<d:current-user-principal><d:href>" + principalHref +
      "</d:href></d:current-user-principal>"));
}

QByteArray home(const QByteArray &requestHref = "/principals/person/", const QByteArray &homeHref = "/calendars/person/") {
  return multi(response(requestHref, "<c:calendar-home-set><d:href>" + homeHref +
      "</d:href></c:calendar-home-set>"));
}

QByteArray collection(bool calendar = false) {
  return calendar ? "<d:resourcetype><d:collection/><c:calendar/></d:resourcetype>"
                  : "<d:resourcetype><d:collection/></d:resourcetype>";
}

QByteArray calendar(const QByteArray &href, const QByteArray &components = "VEVENT") {
  QByteArray properties = collection(true) + "<d:displayname>Work &amp; Home</d:displayname>";
  if (!components.isEmpty())
    properties += "<c:supported-calendar-component-set><c:comp name=\"" + components +
                  "\"/></c:supported-calendar-component-set>";
  return response(href, properties);
}

QByteArray listing(const QByteArray &items = calendar("/calendars/person/work/"),
                   const QByteArray &homeHref = "/calendars/person/") {
  return multi(response(homeHref, collection()) + items);
}

void enqueueSuccess(FakeNetwork &network, const QByteArray &list = listing()) {
  network.replies.enqueue({207, principal()});
  network.replies.enqueue({207, home()});
  network.replies.enqueue({207, list});
}

CalDavProvider::Options fastOptions() { return {1000, 5000}; }

} // namespace

class CalDavProviderTest final : public QObject {
  Q_OBJECT

private slots:
  void canonicalServer_data() {
    QTest::addColumn<QString>("preset");
    QTest::addColumn<QString>("input");
    QTest::addColumn<QString>("expected");
    QTest::newRow("icloud") << QStringLiteral("icloud") << QString{} << QStringLiteral("https://caldav.icloud.com");
    QTest::newRow("yahoo") << QStringLiteral("yahoo") << QStringLiteral("HTTPS://CALDAV.CALENDAR.YAHOO.COM:443/") << QStringLiteral("https://caldav.calendar.yahoo.com");
    QTest::newRow("fastmail") << QStringLiteral("fastmail") << QString{} << QStringLiteral("https://caldav.fastmail.com");
    QTest::newRow("generic") << QStringLiteral("caldav") << server + "/" << server;
    QTest::newRow("nextcloud-prefix") << QStringLiteral("nextcloud") << server + "/cloud/" << server + "/cloud";
    QTest::newRow("explicit-port") << QStringLiteral("caldav") << QStringLiteral("https://dav.example.test:8443/dav/") << QStringLiteral("https://dav.example.test:8443/dav");
    QTest::newRow("unknown-preset") << QStringLiteral("proton") << server << QString{};
    QTest::newRow("wrong-fixed") << QStringLiteral("icloud") << server << QString{};
    const QStringList invalid{QStringLiteral("http://dav.example.test"),
      QStringLiteral("https://user:secret@dav.example.test"), server + "?secret=1", server + "#fragment",
      server + "/a/../b", server + "/a/%2e%2e/b", server + "/a%2fb", server + "/a%5cb",
      server + "/a%252fb", server + "/%0a", server + "/a//b", QStringLiteral("https://dav.example.test:0"),
      server + QString(2050, QLatin1Char('x')), QString{}};
    for (qsizetype i = 0; i < invalid.size(); ++i)
      QTest::newRow(qPrintable(QStringLiteral("unsafe-%1").arg(i))) << QStringLiteral("caldav") << invalid[i] << QString{};
  }

  void canonicalServer() {
    QFETCH(QString, preset);
    QFETCH(QString, input);
    QFETCH(QString, expected);
    QCOMPARE(CalDavProvider::canonicalServer(preset, input), expected);
  }

  void completeMetadataOnlyDiscovery() {
    FakeNetwork network;
    enqueueSuccess(network, listing(calendar("/calendars/person/work/") +
        calendar("/calendars/person/tasks/", "VTODO") + calendar("/calendars/person/all/", "")));
    CalDavProvider provider(&network, fastOptions());
    QSignalSpy done(&provider, &CalDavProvider::discovered);
    QSignalSpy failed(&provider, &CalDavProvider::failed);
    provider.start("caldav", server, user, password);
    QVERIFY(provider.busy());
    QTRY_COMPARE(done.size(), 1);
    QCOMPARE(failed.size(), 0);
    QVERIFY(!provider.busy());
    const auto result = qvariant_cast<CalDavDiscovery>(done.front().front());
    QCOMPARE(result.server, server);
    QCOMPARE(result.principalUrl, server + "/principals/person/");
    QCOMPARE(result.calendarHomeUrl, server + "/calendars/person/");
    QCOMPARE(result.calendars.size(), 2);
    QCOMPARE(result.calendars[0].displayName, QStringLiteral("Work & Home"));
    QVERIFY(validCalDavDiscovery("caldav", result));
    QCOMPARE(network.requests.size(), 3);
    for (qsizetype i = 0; i < network.requests.size(); ++i) {
      const auto &request = network.requests[i];
      QCOMPARE(request.operation, QNetworkAccessManager::CustomOperation);
      QCOMPARE(request.request.attribute(QNetworkRequest::CustomVerbAttribute).toByteArray(), QByteArray("PROPFIND"));
      QCOMPARE(request.request.rawHeader("Depth"), i == 2 ? QByteArray("1") : QByteArray("0"));
      QCOMPARE(request.request.rawHeader("Authorization"), QByteArray("Basic ") + (user.toUtf8() + ':' + password.toUtf8()).toBase64());
      QCOMPARE(request.request.attribute(QNetworkRequest::RedirectPolicyAttribute).toInt(), int(QNetworkRequest::ManualRedirectPolicy));
      QCOMPARE(request.request.attribute(QNetworkRequest::CookieLoadControlAttribute).toInt(), int(QNetworkRequest::Manual));
      QCOMPARE(request.request.attribute(QNetworkRequest::CookieSaveControlAttribute).toInt(), int(QNetworkRequest::Manual));
      QCOMPARE(request.request.attribute(QNetworkRequest::AuthenticationReuseAttribute).toInt(), int(QNetworkRequest::Manual));
      QCOMPARE(request.request.attribute(QNetworkRequest::CacheSaveControlAttribute).toBool(), false);
      QCOMPARE(request.request.sslConfiguration().peerVerifyMode(), QSslSocket::VerifyPeer);
      QVERIFY(!request.body.contains("calendar-data"));
      QVERIFY(!request.body.contains("REPORT"));
      QVERIFY(!request.body.contains(password.toUtf8()));
    }
  }

  void emptyAuthenticatedHome() {
    FakeNetwork network;
    enqueueSuccess(network, listing({}));
    CalDavProvider provider(&network, fastOptions());
    QSignalSpy done(&provider, &CalDavProvider::discovered);
    provider.start("caldav", server, user, password);
    QTRY_COMPARE(done.size(), 1);
    QVERIFY(qvariant_cast<CalDavDiscovery>(done.front().front()).calendars.isEmpty());
  }

  void schedulingCollectionsAreNotCalendars() {
    FakeNetwork network;
    const auto inbox = response("/calendars/person/inbox/", "<d:resourcetype><d:collection/><c:schedule-inbox/></d:resourcetype>");
    const auto outbox = response("/calendars/person/outbox/", "<d:resourcetype><d:collection/><c:schedule-outbox/></d:resourcetype>");
    enqueueSuccess(network, listing(inbox + outbox));
    CalDavProvider provider(&network, fastOptions());
    QSignalSpy done(&provider, &CalDavProvider::discovered);
    provider.start("caldav", server, user, password);
    QTRY_COMPARE(done.size(), 1);
    QVERIFY(qvariant_cast<CalDavDiscovery>(done.front().front()).calendars.isEmpty());
    QCOMPARE(network.requests.size(), 3);
  }

  void typedCollectionsAreNotEntered_data() {
    QTest::addColumn<QByteArray>("type");
    QTest::addColumn<bool>("includeCalendar");
    QTest::newRow("trash") << QByteArray("<x:trash-bin xmlns:x='http://nextcloud.org/ns'/>") << true;
    QTest::newRow("notifications") << QByteArray("<x:notification xmlns:x='http://calendarserver.org/ns/'/>") << true;
    QTest::newRow("subscribed") << QByteArray("<x:subscribed xmlns:x='http://calendarserver.org/ns/'/>") << true;
    QTest::newRow("addressbook") << QByteArray("<x:addressbook xmlns:x='urn:ietf:params:xml:ns:carddav'/>") << true;
    QTest::newRow("vendor") << QByteArray("<x:extra xmlns:x='urn:test'/>") << true;
    QTest::newRow("extras-only") << QByteArray("<x:extra xmlns:x='urn:test'/>") << false;
  }

  void typedCollectionsAreNotEntered() {
    QFETCH(QByteArray, type);
    QFETCH(bool, includeCalendar);
    FakeNetwork network;
    auto items = response("/calendars/person/other/", "<d:resourcetype><d:collection/>" + type + "</d:resourcetype>");
    if (includeCalendar) {
      items += response("/calendars/person/mixed/", "<d:resourcetype>" + type +
                        "<c:calendar/><d:collection/></d:resourcetype>");
      items += calendar("/calendars/person/tasks/", "VTODO");
    }
    enqueueSuccess(network, listing(items));
    CalDavProvider provider(&network, fastOptions());
    QSignalSpy done(&provider, &CalDavProvider::discovered);
    QSignalSpy failed(&provider, &CalDavProvider::failed);
    provider.start("caldav", server, user, password);
    QTRY_VERIFY(!provider.busy());
    QCOMPARE(failed.size(), 0);
    QCOMPARE(done.size(), 1);
    const auto result = qvariant_cast<CalDavDiscovery>(done.front().front());
    QCOMPARE(result.calendars.size(), includeCalendar ? 1 : 0);
    if (includeCalendar)
      QCOMPARE(result.calendars.first().url, server + "/calendars/person/mixed/");
    QCOMPARE(network.requests.size(), 3);
  }

  void namespacesAndSplitPropstats() {
    FakeNetwork network;
    auto first = principal();
    first.replace("d:", "p:").replace("xmlns:d", "xmlns:p");
    network.replies.enqueue({207, first});
    network.replies.enqueue({207, home()});
    const auto child = QByteArray("<d:response><d:href>/calendars/person/work/</d:href>") +
        propstat(collection(true)) + propstat("<d:displayname>Denied name</d:displayname>", 403) +
        propstat("<d:displayname>Allowed name</d:displayname>") + "</d:response>";
    network.replies.enqueue({207, listing(child)});
    CalDavProvider provider(&network, fastOptions());
    QSignalSpy done(&provider, &CalDavProvider::discovered);
    provider.start("caldav", server, user, password);
    QTRY_COMPARE(done.size(), 1);
    QCOMPARE(qvariant_cast<CalDavDiscovery>(done.front().front()).calendars.front().displayName, QStringLiteral("Allowed name"));
  }

  void absentOptionalProperties_data() {
    QTest::addColumn<bool>("statusFirst");
    QTest::newRow("status-after-property") << false;
    QTest::newRow("status-before-property") << true;
  }

  void absentOptionalProperties() {
    QFETCH(bool, statusFirst);
    FakeNetwork network;
    const QByteArray empty = "<c:supported-calendar-component-set/><d:displayname/>";
    const QByteArray absent = statusFirst
        ? "<d:propstat><d:status>HTTP/1.1 404 Not Found</d:status><d:prop>" + empty + "</d:prop></d:propstat>"
        : propstat(empty, 404);
    const auto child = QByteArray("<d:response><d:href>/calendars/person/work/</d:href>") +
        propstat(collection(true)) + absent + "</d:response>";
    enqueueSuccess(network, listing(child));
    CalDavProvider provider(&network, fastOptions());
    QSignalSpy done(&provider, &CalDavProvider::discovered);
    provider.start("caldav", server, user, password);
    QTRY_COMPARE(done.size(), 1);
    const auto result = qvariant_cast<CalDavDiscovery>(done.front().front());
    QCOMPARE(result.calendars.size(), 1);
    QVERIFY(result.calendars.front().displayName.isEmpty());
  }

  void malformedDiscovery_data() {
    QTest::addColumn<int>("stage");
    QTest::addColumn<QByteArray>("body");
    QTest::addColumn<QString>("code");
    QTest::newRow("wrong-root-namespace") << 0 << QByteArray("<multistatus/>") << QStringLiteral("invalid-response");
    QTest::newRow("broken-xml") << 0 << QByteArray("<d:multistatus xmlns:d=\"DAV:\">") << QStringLiteral("invalid-response");
    QTest::newRow("dtd") << 0 << QByteArray("<!DOCTYPE multistatus [<!ENTITY x 'secret'>]>") + principal() << QStringLiteral("invalid-response");
    QTest::newRow("external-entity") << 0 << QByteArray("<!DOCTYPE multistatus SYSTEM 'file:///etc/passwd'>") + principal() << QStringLiteral("invalid-response");
    QTest::newRow("body-limit") << 0 << QByteArray(1024 * 1024 + 1, 'x') << QStringLiteral("invalid-response");
    QTest::newRow("depth-limit") << 0 << QByteArray("<a>").repeated(33) + QByteArray("</a>").repeated(33) << QStringLiteral("invalid-response");
    QTest::newRow("token-limit") << 0 << multi(QByteArray("<unknown/>").repeated(17000)) << QStringLiteral("invalid-response");
    QTest::newRow("resource-limit") << 2 << multi(response("/calendars/person/", collection()).repeated(513)) << QStringLiteral("invalid-response");
    QTest::newRow("trailing-document") << 0 << principal() + "<other/>" << QStringLiteral("invalid-response");
    QTest::newRow("wrong-response-href") << 0 << principal("/other") << QStringLiteral("invalid-response");
    QTest::newRow("unauthenticated") << 0 << multi(response("/", "<d:current-user-principal><d:unauthenticated/></d:current-user-principal>")) << QStringLiteral("credentials-rejected");
    QTest::newRow("failed-principal-prop") << 0 << multi(response("/", "<d:current-user-principal><d:href>/p/</d:href></d:current-user-principal>", 404)) << QStringLiteral("discovery-unavailable");
    QTest::newRow("wrong-principal-namespace") << 0 << multi(response("/", "<c:current-user-principal><d:href>/p/</d:href></c:current-user-principal>")) << QStringLiteral("discovery-unavailable");
    QTest::newRow("duplicate-principal-property") << 0 << multi(response("/", "<d:current-user-principal/><d:current-user-principal/>")) << QStringLiteral("invalid-response");
    QTest::newRow("duplicate-successful-propstats") << 0 << multi(QByteArray("<d:response><d:href>/</d:href>") + propstat("<d:current-user-principal><d:href>/p/</d:href></d:current-user-principal>").repeated(2) + "</d:response>") << QStringLiteral("invalid-response");
    QTest::newRow("multiple-principals") << 0 << multi(response("/", "<d:current-user-principal><d:href>/p/</d:href><d:href>/q/</d:href></d:current-user-principal>")) << QStringLiteral("discovery-unavailable");
    QTest::newRow("multiple-homes") << 1 << multi(response("/principals/person/", "<c:calendar-home-set><d:href>/a/</d:href><d:href>/b/</d:href></c:calendar-home-set>")) << QStringLiteral("discovery-unavailable");
    QTest::newRow("missing-home-resource") << 2 << multi(calendar("/calendars/person/work/")) << QStringLiteral("discovery-unavailable");
    QTest::newRow("home-not-collection") << 2 << multi(response("/calendars/person/", "<d:resourcetype/>")) << QStringLiteral("discovery-unavailable");
    QTest::newRow("nested-only-layout") << 2 << listing(response("/calendars/person/nested/", collection())) << QStringLiteral("discovery-unavailable");
    QTest::newRow("nested-partial-layout") << 2 << listing(calendar("/calendars/person/work/") + response("/calendars/person/nested/", collection())) << QStringLiteral("discovery-unavailable");
    QTest::newRow("collection-with-child") << 2 << multi(response("/calendars/person/", "<d:resourcetype><d:collection><other/></d:collection></d:resourcetype>")) << QStringLiteral("invalid-response");
    QTest::newRow("collection-with-text") << 2 << multi(response("/calendars/person/", "<d:resourcetype><d:collection>not empty</d:collection></d:resourcetype>")) << QStringLiteral("invalid-response");
    QTest::newRow("duplicate-calendar") << 2 << listing(calendar("/calendars/person/work/") + calendar("/calendars/person/work/")) << QStringLiteral("unsafe-endpoint");
    QTest::newRow("foreign-calendar") << 2 << listing(calendar("https://evil.example.test/cal/")) << QStringLiteral("unsafe-endpoint");
    QTest::newRow("calendar-outside-home") << 2 << listing(calendar("/unrelated/")) << QStringLiteral("discovery-unavailable");
    const QByteArray type = "<d:resourcetype><d:collection/><x:extra xmlns:x='urn:test'/></d:resourcetype>";
    const auto extra = response("/calendars/person/other/", type);
    QTest::newRow("duplicate-extra") << 2 << listing(extra + extra) << QStringLiteral("unsafe-endpoint");
    QTest::newRow("foreign-extra") << 2 << listing(response("https://elsewhere.example.test/other/", type)) << QStringLiteral("unsafe-endpoint");
    QTest::newRow("unsafe-extra-label") << 2 << listing(response("/calendars/person/other/", type +
        "<d:displayname>&#x202E;other</d:displayname>")) << QStringLiteral("invalid-response");
    QTest::newRow("unsafe-calendar-label") << 2 << listing(response("/calendars/person/work/", collection(true) + "<d:displayname>&#x202E;evil</d:displayname>")) << QStringLiteral("invalid-response");
    QTest::newRow("no-successful-types") << 2 << multi(response("/calendars/person/", collection(), 403)) << QStringLiteral("discovery-unavailable");
    const QList<QByteArray> unsafe{"https://evil.example.test/p/", "http://dav.example.test/p/", "/a/../p/", "/a/%2e%2e/p/", "/p/?token=secret", "/p/#fragment", "https://user:secret@dav.example.test/p/"};
    for (qsizetype i = 0; i < unsafe.size(); ++i)
      QTest::newRow(qPrintable(QStringLiteral("unsafe-principal-%1").arg(i))) << 0 << principal("/", unsafe[i]) << QStringLiteral("unsafe-endpoint");
  }

  void malformedDiscovery() {
    QFETCH(int, stage);
    QFETCH(QByteArray, body);
    QFETCH(QString, code);
    FakeNetwork network;
    if (stage > 0)
      network.replies.enqueue({207, principal()});
    if (stage > 1)
      network.replies.enqueue({207, home()});
    network.replies.enqueue({207, body});
    CalDavProvider provider(&network, fastOptions());
    QSignalSpy failed(&provider, &CalDavProvider::failed);
    QSignalSpy done(&provider, &CalDavProvider::discovered);
    provider.start("caldav", server, user, password);
    QTRY_COMPARE(failed.size(), 1);
    QCOMPARE(failed.front().front().toString(), code);
    QCOMPARE(done.size(), 0);
    QVERIFY(!provider.busy());
    QCOMPARE(network.requests.size(), stage + 1);
  }

  void extraCannotSwitchIcloudPools() {
    FakeNetwork network;
    const QByteArray pool = "https://p123-caldav.icloud.com";
    network.replies.enqueue({207, principal("/", pool + "/123/principal/")});
    network.replies.enqueue({207, home("/123/principal/", pool + "/123/calendars/")});
    network.replies.enqueue({207, listing(response("https://p456-caldav.icloud.com/123/calendars/inbox/",
        "<d:resourcetype><d:collection/><c:schedule-inbox/></d:resourcetype>"), "/123/calendars/")});
    CalDavProvider provider(&network, fastOptions());
    QSignalSpy failed(&provider, &CalDavProvider::failed);
    provider.start("icloud", {}, user, password);
    QTRY_VERIFY(!provider.busy());
    QCOMPARE(failed.size(), 1);
    QCOMPARE(failed.front().front().toString(), QStringLiteral("unsafe-endpoint"));
    QCOMPARE(network.requests.size(), 3);
  }

  void icloudPoolsAreNarrowlyQualified() {
    FakeNetwork network;
    const QByteArray pool = "https://p123-caldav.icloud.com";
    network.replies.enqueue({207, principal("/", pool + "/123/principal/")});
    network.replies.enqueue({207, home("/123/principal/", pool + "/123/calendars/")});
    network.replies.enqueue({207, listing(calendar("/123/calendars/work/"), "/123/calendars/")});
    CalDavProvider provider(&network, fastOptions());
    QSignalSpy done(&provider, &CalDavProvider::discovered);
    provider.start("icloud", {}, user, password);
    QTRY_COMPARE(done.size(), 1);
    QCOMPARE(network.requests[0].request.url(), QUrl("https://caldav.icloud.com/"));
    QCOMPARE(network.requests[1].request.url().host(), QStringLiteral("p123-caldav.icloud.com"));
    const QString fixed = QStringLiteral("https://caldav.icloud.com");
    const QStringList rejected{QStringLiteral("https://evil.icloud.com/p/"), QStringLiteral("https://p1-caldav.icloud.com.evil.test/p/"),
      QStringLiteral("https://p1-caldav.icloud.com:8443/p/"), QStringLiteral("http://p1-caldav.icloud.com/p/"),
      QStringLiteral("https://p-caldav.icloud.com/p/"), QStringLiteral("https://caldav.icloud.com./p/")};
    for (const auto &url : rejected)
      QVERIFY(!calDavEndpointAllowed("icloud", fixed, QUrl(url)));
  }

  void nextcloudInstancePrefix() {
    FakeNetwork network;
    network.replies.enqueue({207, principal("/cloud/remote.php/dav/", "/cloud/remote.php/dav/principals/person/")});
    network.replies.enqueue({207, home("/cloud/remote.php/dav/principals/person/", "/cloud/remote.php/dav/calendars/person/")});
    network.replies.enqueue({207, listing({}, "/cloud/remote.php/dav/calendars/person/")});
    CalDavProvider provider(&network, fastOptions());
    QSignalSpy done(&provider, &CalDavProvider::discovered);
    provider.start("nextcloud", server + "/cloud", user, password);
    QTRY_COMPARE(done.size(), 1);
    QCOMPARE(network.requests.front().request.url(), QUrl(server + "/cloud/remote.php/dav/"));
    QVERIFY(!calDavEndpointAllowed("nextcloud", server + "/cloud", QUrl(server + "/cloud2/private")));
    QVERIFY(!calDavEndpointAllowed("nextcloud", server + "/cloud", QUrl(server + "/outside")));
  }

  void sameOriginRedirectPreservesMethod() {
    FakeNetwork network;
    network.replies.enqueue({307, {}, QUrl("/dav/")});
    network.replies.enqueue({207, principal("/dav/")});
    network.replies.enqueue({207, home()});
    network.replies.enqueue({207, listing()});
    CalDavProvider provider(&network, fastOptions());
    QSignalSpy done(&provider, &CalDavProvider::discovered);
    provider.start("caldav", server, user, password);
    QTRY_COMPARE(done.size(), 1);
    QCOMPARE(network.requests.size(), 4);
    QCOMPARE(network.requests[0].body, network.requests[1].body);
    QCOMPARE(network.requests[1].request.attribute(QNetworkRequest::CustomVerbAttribute).toByteArray(), QByteArray("PROPFIND"));
  }

  void unsafeRedirects_data() {
    QTest::addColumn<int>("status");
    QTest::addColumn<QString>("url");
    QTest::newRow("cross-origin") << 301 << QStringLiteral("https://evil.example.test/dav/");
    QTest::newRow("port-change") << 302 << QStringLiteral("https://dav.example.test:8443/dav/");
    QTest::newRow("downgrade") << 307 << QStringLiteral("http://dav.example.test/dav/");
    QTest::newRow("see-other") << 303 << QStringLiteral("/dav/");
    QTest::newRow("traversal") << 308 << QStringLiteral("/a/../dav/");
    QTest::newRow("loop") << 301 << QStringLiteral("/");
    QTest::newRow("userinfo") << 301 << QStringLiteral("https://person:secret@dav.example.test/dav/");
  }

  void unsafeRedirects() {
    QFETCH(int, status);
    QFETCH(QString, url);
    FakeNetwork network;
    network.replies.enqueue({status, {}, QUrl(url)});
    CalDavProvider provider(&network, fastOptions());
    QSignalSpy failed(&provider, &CalDavProvider::failed);
    provider.start("caldav", server, user, password);
    QTRY_COMPARE(failed.size(), 1);
    QCOMPARE(failed.front().front().toString(), QStringLiteral("unsafe-endpoint"));
    QCOMPARE(network.requests.size(), 1);
  }

  void redirectBound() {
    FakeNetwork network;
    for (int i = 0; i < 6; ++i)
      network.replies.enqueue({301, {}, QUrl(server + QStringLiteral("/redirect-%1/").arg(i))});
    CalDavProvider provider(&network, fastOptions());
    QSignalSpy failed(&provider, &CalDavProvider::failed);
    provider.start("caldav", server, user, password);
    QTRY_COMPARE(failed.size(), 1);
    QCOMPARE(failed.front().front().toString(), QStringLiteral("unsafe-endpoint"));
    QCOMPARE(network.requests.size(), 6);
  }

  void genericRootWellKnownFallback() {
    FakeNetwork network;
    network.replies.enqueue({404, {}, {}, QNetworkReply::ContentNotFoundError});
    network.replies.enqueue({301, {}, QUrl("/dav/")});
    network.replies.enqueue({207, principal("/dav/")});
    network.replies.enqueue({207, home()});
    network.replies.enqueue({207, listing()});
    CalDavProvider provider(&network, fastOptions());
    QSignalSpy done(&provider, &CalDavProvider::discovered);
    provider.start("caldav", server, user, password);
    QTRY_COMPARE(done.size(), 1);
    QCOMPARE(network.requests[1].request.url().path(), QStringLiteral("/.well-known/caldav"));
  }

  void redirectDoesNotOverrideTransportFailure() {
    FakeNetwork network;
    network.replies.enqueue({302, {}, QUrl("/dav/"), QNetworkReply::RemoteHostClosedError});
    CalDavProvider provider(&network, fastOptions());
    QSignalSpy failed(&provider, &CalDavProvider::failed);
    provider.start("caldav", server, user, password);
    QTRY_COMPARE(failed.size(), 1);
    QCOMPARE(failed.front().front().toString(), QStringLiteral("network"));
    QCOMPARE(network.requests.size(), 1);
  }

  void failures_data() {
    QTest::addColumn<int>("status");
    QTest::addColumn<int>("error");
    QTest::addColumn<QString>("code");
    QTest::newRow("credential") << 401 << int(QNetworkReply::AuthenticationRequiredError) << QStringLiteral("credentials-rejected");
    QTest::newRow("permission") << 403 << int(QNetworkReply::ContentAccessDenied) << QStringLiteral("access-denied");
    QTest::newRow("rate-limit") << 429 << int(QNetworkReply::NoError) << QStringLiteral("server-unavailable");
    QTest::newRow("server") << 503 << int(QNetworkReply::ServiceUnavailableError) << QStringLiteral("server-unavailable");
    QTest::newRow("tls") << 0 << int(QNetworkReply::SslHandshakeFailedError) << QStringLiteral("tls");
    QTest::newRow("offline") << 0 << int(QNetworkReply::HostNotFoundError) << QStringLiteral("network");
    QTest::newRow("timeout") << 0 << int(QNetworkReply::TimeoutError) << QStringLiteral("timed-out");
    QTest::newRow("non-dav-success") << 200 << int(QNetworkReply::NoError) << QStringLiteral("invalid-response");
  }

  void failures() {
    QFETCH(int, status);
    QFETCH(int, error);
    QFETCH(QString, code);
    FakeNetwork network;
    network.replies.enqueue({status, {}, {}, QNetworkReply::NetworkError(error)});
    CalDavProvider provider(&network, fastOptions());
    QSignalSpy failed(&provider, &CalDavProvider::failed);
    provider.start("caldav", server, user, password);
    QTRY_COMPARE(failed.size(), 1);
    QCOMPARE(failed.front().front().toString(), code);
    QVERIFY(!provider.busy());
  }

  void invalidCredentialsNeverSend() {
    FakeNetwork network;
    CalDavProvider provider(&network, fastOptions());
    QSignalSpy failed(&provider, &CalDavProvider::failed);
    provider.start("caldav", server, "user:bad", password);
    provider.start("caldav", server, user, QString{});
    provider.start("caldav", server, user, QStringLiteral("secret\n"));
    QCOMPARE(failed.size(), 3);
    QCOMPARE(network.requests.size(), 0);
  }

  void cancellationReplacementAndTimeout() {
    FakeNetwork network;
    network.replies.enqueue({207, {}, {}, QNetworkReply::NoError, true});
    CalDavProvider provider(&network, {30, 100});
    QSignalSpy done(&provider, &CalDavProvider::discovered);
    QSignalSpy failed(&provider, &CalDavProvider::failed);
    provider.start("caldav", server, user, password);
    provider.cancel();
    QVERIFY(!provider.busy());
    QTest::qWait(40);
    QCOMPARE(failed.size(), 0);
    enqueueSuccess(network);
    provider.start("caldav", server, user, password);
    QTRY_COMPARE(done.size(), 1);
    network.replies.enqueue({207, {}, {}, QNetworkReply::NoError, true});
    provider.start("caldav", server, user, password);
    QTRY_COMPARE(failed.size(), 1);
    QCOMPARE(failed.front().front().toString(), QStringLiteral("timed-out"));
    QVERIFY(!provider.busy());
  }

  void metadataValidation() {
    CalDavDiscovery result{server, server + "/principals/person/", server + "/calendars/person/",
      {{server + "/calendars/person/work/", QStringLiteral("Work")}}};
    QVERIFY(validCalDavDiscovery("caldav", result));
    auto invalid = result;
    invalid.calendars.push_back(invalid.calendars.front());
    QVERIFY(!validCalDavDiscovery("caldav", invalid));
    invalid = result;
    invalid.principalUrl = "https://other.example.test/principal/";
    QVERIFY(!validCalDavDiscovery("caldav", invalid));
    invalid = result;
    invalid.calendars[0].displayName = QString(257, QLatin1Char('a'));
    QVERIFY(!validCalDavDiscovery("caldav", invalid));
  }
};

QTEST_GUILESS_MAIN(CalDavProviderTest)
#include "caldav_provider_test.moc"
