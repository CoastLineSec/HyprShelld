#include "settings/contact_accounts_client.h"

#include <QSignalSpy>
#include <QTest>

using namespace HyprShelld::Settings;

class UnverifiedAccounts final : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.hyprshelld.Accounts.Contacts1")
public:
    int calls = 0;
public slots:
    QByteArray Manage(const QByteArray &)
    {
        ++calls;
        return R"({"ok":true})";
    }
};

class ContactAccountsClientTest final : public QObject
{
    Q_OBJECT
private slots:
    void fastmailContactsPromptIsBoundToTheExpectedGrant()
    {
        const QString address = QStringLiteral("https://api.fastmail.com/oauth/authorize?client_id=fixture"
            "&redirect_uri=http%3A%2F%2F127.0.0.1%3A47000%2Fhyprshelld%2Ffastmail"
            "&response_type=code&scope=urn%3Aietf%3Aparams%3Ajmap%3Acore%20urn%3Aietf%3Aparams%3Ajmap%3Acontacts"
            "&state=test&code_challenge_method=S256&code_challenge=") + QString(43, 'A');
        QVERIFY(validContactsAuthorizationUrl(QUrl(address), "fastmail-jmap", false));
        for (const auto &url : {address + "#extra", address + "&scope=mail",
                                QString(address).replace("contacts", "mail"),
                                QString(address).replace("127.0.0.1", "example.test"),
                                QString(address).replace("api.fastmail.com", "login.example.test"),
                                QString(address).replace("api.fastmail.com", "name@api.fastmail.com"),
                                QString(address).replace("S256", "other")})
            QVERIFY(!validContactsAuthorizationUrl(QUrl(url), "fastmail-jmap", false));
    }

    void googleAuthorizationChecksReadAndWriteScopes()
    {
        const QString address = QStringLiteral("https://accounts.google.com/o/oauth2/v2/auth?client_id=fixture"
            "&redirect_uri=http://127.0.0.1:41000/oauth2/callback&response_type=code"
            "&scope=openid%20email%20https://www.googleapis.com/auth/contacts.readonly"
            "&access_type=offline&prompt=consent%20select_account&state=test&nonce=nonce"
            "&code_challenge_method=S256&code_challenge=") + QString(43, 'A');
        const QUrl readOnly(address);
        const QUrl writable(QString(address).remove(".readonly"));
        QVERIFY(validContactsAuthorizationUrl(readOnly, "google", false));
        QVERIFY(validContactsAuthorizationUrl(writable, "google", true));
        QVERIFY(!validContactsAuthorizationUrl(readOnly, "google", true));
        QVERIFY(!validContactsAuthorizationUrl(writable, "google", false));
        QVERIFY(!validContactsAuthorizationUrl(readOnly, "fastmail-jmap", false));
        for (const auto &url : {address + "&scope=gmail", QString(address).replace("nonce=nonce", "nonce="),
                                QString(address).replace("contacts.readonly", "contacts.other.readonly"),
                                QString(address).replace("accounts.google.com", "login.example.test"),
                                QString(address).replace("/oauth2/callback", "/hyprshelld/fastmail")})
            QVERIFY(!validContactsAuthorizationUrl(QUrl(url), "google", false));
    }

    void microsoftContactsScopeRequiresTheRegisteredLocalCallback()
    {
        const QString address = QStringLiteral("https://login.microsoftonline.com/common/oauth2/v2.0/authorize?"
            "client_id=fixture&redirect_uri=http://localhost:43000/hyprshelld/microsoft&response_type=code"
            "&response_mode=query&scope=openid%20profile%20email%20Contacts.Read%20offline_access"
            "&prompt=select_account&state=test&nonce=nonce&code_challenge_method=S256&code_challenge=") + QString(43, 'A');
        const QUrl readOnly(address);
        const QUrl writable(QString(address).replace("Contacts.Read", "Contacts.ReadWrite"));
        QVERIFY(validContactsAuthorizationUrl(readOnly, "microsoft", false));
        QVERIFY(validContactsAuthorizationUrl(writable, "microsoft", true));
        QVERIFY(!validContactsAuthorizationUrl(readOnly, "microsoft", true));
        QVERIFY(!validContactsAuthorizationUrl(writable, "microsoft", false));
        QVERIFY(!validContactsAuthorizationUrl(readOnly, "google", false));
        for (const auto &url : {address + "&scope=Mail.Read", QString(address).replace("Contacts.Read", "People.Read"),
                                QString(address).replace("localhost", "127.0.0.1"),
                                QString(address).replace("login.microsoftonline.com", "login.example.test"),
                                QString(address).replace("/hyprshelld/microsoft", "/oauth2/callback")})
            QVERIFY(!validContactsAuthorizationUrl(QUrl(url), "microsoft", false));
    }

    void cancelBeforeDispatch()
    {
        ContactAccountsClient client(QDBusConnection::sessionBus());
        QSignalSpy response(&client, &ContactAccountsClient::finished);
        QVERIFY(client.request({{"action", "discover"}, {"provider", "fastmail-jmap"}, {"label", "Fixture"}}));
        client.cancelSignIn();
        QTRY_COMPARE(response.count(), 1);
        const auto result = response.first().first().toMap();
        QVERIFY(!result.value("ok").toBool());
        QVERIFY(result.value("error").toString().contains("cancelled"));
    }

    void discoveryRequiresVerifiedOwner()
    {
        auto bus = QDBusConnection::sessionBus();
        UnverifiedAccounts fake;
        QVERIFY(bus.registerObject("/org/hyprshelld/Accounts1/Contacts", &fake, QDBusConnection::ExportAllSlots));
        QVERIFY(bus.registerService("org.hyprshelld.Accounts1"));
        ContactAccountsClient client(bus);
        QSignalSpy response(&client, &ContactAccountsClient::finished);
        QVERIFY(client.request({{"action", "discover"}, {"password", "fixture-only"}}));
        QVERIFY(!client.request({{"action", "status"}}));
        QTRY_COMPARE(response.count(), 1);
        QVERIFY(!client.busy());
        const auto result = response.first().first().toMap();
        QVERIFY(!result.value("ok").toBool());
        QVERIFY(!result.value("error").toString().isEmpty());
        QVERIFY(!result.value("error").toString().contains("fixture-only"));
        QCOMPARE(fake.calls, 0);
        QVERIFY(bus.unregisterService("org.hyprshelld.Accounts1"));
        bus.unregisterObject("/org/hyprshelld/Accounts1/Contacts");
    }
};

QTEST_GUILESS_MAIN(ContactAccountsClientTest)
#include "contact_accounts_client_test.moc"
