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
