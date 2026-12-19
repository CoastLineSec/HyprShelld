#include "email_contacts.h"

#include <QDBusServiceWatcher>
#include <QSignalSpy>
#include <QTest>

using namespace HyprShelld;

class UnverifiedContacts final : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.hyprshelld.Contacts1")
public:
    int calls = 0;
public slots:
    QByteArray EmailSuggestions(const QString &, bool)
    {
        ++calls;
        return R"({"ok":true,"granted":true,"candidates":["forged@example.test"]})";
    }
};

class EmailContactsTest final : public QObject {
    Q_OBJECT
private slots:
    void noProfile()
    {
        EmailContacts contacts(QDBusConnection::sessionBus());
        contacts.bindProfile("invalid", "Invalid");
        QVERIFY(!contacts.granted());
        QVERIFY(!contacts.requestAccess());
        QVERIFY(!contacts.pick());
        QVERIFY(!contacts.review("example@example.test", "view"));
        QVERIFY(!contacts.importCard("BEGIN:VCARD"));
        QVERIFY(!contacts.busy());
    }

    void unverifiedOwnerAndProfileChange()
    {
        auto bus = QDBusConnection::sessionBus();
        UnverifiedContacts fake;
        QVERIFY(bus.registerObject("/org/hyprshelld/Contacts1", &fake, QDBusConnection::ExportAllSlots));
        QVERIFY(bus.registerService("org.hyprshelld.Contacts1"));
        EmailContacts contacts(bus);
        QSignalSpy picks(&contacts, &EmailContacts::picked);
        contacts.bindProfile(QString(64, 'a'), "First", false);
        QVERIFY(!contacts.busy());
        contacts.bindProfile(QString(64, 'a'), "First");
        QVERIFY(!contacts.review("bad address", "create"));
        QVERIFY(!contacts.review("test@example.test", "unknown"));
        QVERIFY(!contacts.importCard(QByteArray(8 * 1024 * 1024 + 1,'x')));
        contacts.bindProfile(QString(64, 'b'), "Second");
        QTRY_VERIFY(!contacts.busy());
        QCOMPARE(fake.calls, 0);
        QVERIFY(contacts.candidates().isEmpty());
        QVERIFY(!contacts.granted());
        contacts.revoke();
        QTRY_VERIFY(!contacts.busy());
        QVERIFY(!contacts.error().isEmpty());
        QVERIFY(bus.unregisterService("org.hyprshelld.Contacts1"));
        contacts.bindProfile({}, {});
        QVERIFY(!contacts.busy());
        QVERIFY(contacts.error().isEmpty());
        QCOMPARE(picks.count(), 0);
        bus.unregisterObject("/org/hyprshelld/Contacts1");
    }
};

QTEST_GUILESS_MAIN(EmailContactsTest)
#include "email_contacts_test.moc"
