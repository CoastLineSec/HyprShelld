#include "network_portal_client.h"
#include <QTest>
using HyprShelld::NetworkPortalClient;

class NetworkPortalTest : public QObject {
    Q_OBJECT
private slots:
    void portalUris();
    void captiveResponse();
};

void NetworkPortalTest::portalUris() {
        const QString check = QStringLiteral("http://check.example.test/check");
        QVERIFY(NetworkPortalClient::portalUrl(check, true).isValid());
        QVERIFY(NetworkPortalClient::portalUrl(check, false).isEmpty());
        for (const auto *bad : {"file:///etc/passwd", "https://user@host.test/", "https://@host.test", "//host.test", "https://", "javascript:noop"})
            QVERIFY(NetworkPortalClient::portalUrl(bad, true).isEmpty());
    }

void NetworkPortalTest::captiveResponse() {
        bool online = true;
        const QByteArray valid = R"({"captive":true,"user-portal-url":"https://signin.example.test/"})";
        QCOMPARE(NetworkPortalClient::userPortal(valid, &online).host(), QString("signin.example.test"));
        QVERIFY(!online);
        QVERIFY(NetworkPortalClient::userPortal(R"({"captive":false})", &online).isEmpty());
        QVERIFY(online);
        for (const auto body : {R"({"captive":"true","user-portal-url":"https://host.test"})", "[]", "{}", R"({"captive":true,"user-portal-url":"http://host.test"})"}) {
            QVERIFY(NetworkPortalClient::userPortal(body, &online).isEmpty()); QVERIFY(!online);
        }
}
QTEST_APPLESS_MAIN(NetworkPortalTest)
#include "network_portal_test.moc"
