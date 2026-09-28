#include "calendard/accounts_handoff.h"
#include "calendar/calendar_controller.h"
#include "qml/HyprShelld/Client/accounts_client.h"

#include <QDBusConnectionInterface>
#include <QDBusVirtualObject>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QtTest>

using namespace HyprShelld;

namespace {
const QString serviceName = QStringLiteral("org.hyprshelld.Accounts1");
const QString objectPath = QStringLiteral("/org/hyprshelld/Accounts1");
const QString accountId = QStringLiteral("be13cfcf-1d50-49f9-ae5b-9b1bfbc946ad");
const QString firstSource = QStringLiteral("46f1b1cf-26d8-49a4-a06b-dddc9e85d3bb");
const QString secondSource = QStringLiteral("a28f7802-5872-4f54-a624-9d749bd387a1");

QString encoded(const QJsonObject &object)
{
    return QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Compact));
}

QString snapshot(bool ready, const QString &sourceUid = {},
                 const QString &pool = QStringLiteral("p12-caldav.icloud.com"))
{
    QJsonArray accounts;
    QJsonArray sources;
    if (!sourceUid.isEmpty()) {
        const QString origin = QStringLiteral("https://") + pool;
        const QString principal = origin + QStringLiteral("/principal/user/");
        const QString home = origin + QStringLiteral("/home/user/");
        const QString collection = home + QStringLiteral("personal/");
        accounts.append(QJsonObject{
            {"id", accountId}, {"provider", "icloud"},
            {"server", "https://caldav.icloud.com"}, {"identity", principal},
            {"displayName", "Example User"}, {"status", "saved"},
            {"lastChecked", "2026-09-27T12:00:00.000Z"}, {"busy", false},
            {"removalPending", false}, {"calendarOnly", true},
            {"calendarStatus", "saved"},
            {"calendar", QJsonObject{{"server", "https://caldav.icloud.com"},
                {"principal", principal}, {"home", home},
                {"lastChecked", "2026-09-27T12:00:00.000Z"},
                {"calendars", QJsonArray{QJsonObject{{"url", collection},
                    {"displayName", "Personal"}}}}}},
            {"calendarSharing", QJsonObject{{"enabled", true},
                {"status", "active"}, {"errorCode", ""}}}});
        sources.append(QJsonObject{{"sourceUid", sourceUid}, {"accountId", accountId},
            {"accountName", "Example User"}, {"displayName", "Personal"},
            {"provider", "icloud"}, {"url", collection},
            {"loginName", "person@example.test"},
            {"syncState", "active:98b4dc5a-fd48-493e-b756-31a6d92cbd87"},
            {"retained", false}, {"status", "active"}, {"errorCode", ""}});
    }
    return encoded(QJsonObject{{"version", 1},
        {"storeState", ready ? "ready" : "unavailable"},
        {"errorCode", ready ? "" : "store-unavailable"},
        {"accounts", accounts}, {"busy", false}, {"caldavAvailable", true},
        {"calendarSharingAvailable", ready}, {"calendarSources", sources}});
}

class FakeAccounts final : public QDBusVirtualObject {
public:
    QString current = snapshot(true, firstSource);
    int snapshotCalls = 0;

    QString introspect(const QString &) const override { return {}; }

    bool publish(const QDBusConnection &connection)
    {
        auto signal = QDBusMessage::createSignal(objectPath, serviceName,
                                                  QStringLiteral("SnapshotChanged"));
        signal.setArguments({current});
        return connection.send(signal);
    }

    bool handleMessage(const QDBusMessage &message,
                       const QDBusConnection &connection) override
    {
        if (message.interface() != serviceName
            || message.member() != QStringLiteral("GetSnapshot"))
            return false;
        ++snapshotCalls;
        connection.send(message.createReply(QVariantList{current}));
        return true;
    }
};
} // namespace

class AccountsHandoffTest final : public QObject {
    Q_OBJECT

    QDBusConnection clientBus_ = QDBusConnection::sessionBus();
    QDBusConnection serviceBus_{QStringLiteral("accounts-handoff-disconnected")};
    FakeAccounts service_;
    int serial_ = 0;

    QString accountSourceId(const CalendarController &calendar) const
    {
        for (const auto &entry : calendar.calendars()) {
            const auto row = entry.toMap();
            if (!row.value(QStringLiteral("local")).toBool())
                return row.value(QStringLiteral("sourceId")).toString();
        }
        return {};
    }

private slots:
    void initTestCase()
    {
        QVERIFY(clientBus_.isConnected());
        const auto names = clientBus_.interface()->activatableServiceNames();
        QVERIFY(names.isValid());
        QCOMPARE(names.value(), QStringList{QStringLiteral("org.freedesktop.DBus")});
    }

    void init()
    {
        service_.current = snapshot(true, firstSource);
        service_.snapshotCalls = 0;
        const QString connectionName = QStringLiteral("accounts-handoff-")
            + QString::number(++serial_);
        serviceBus_ = QDBusConnection::connectToBus(QDBusConnection::SessionBus,
                                                     connectionName);
        QVERIFY(serviceBus_.isConnected());
        QVERIFY(serviceBus_.registerVirtualObject(objectPath, &service_));
        QVERIFY(serviceBus_.registerService(serviceName));
    }

    void cleanup()
    {
        const QString connectionName = serviceBus_.name();
        serviceBus_.unregisterService(serviceName);
        serviceBus_.unregisterObject(objectPath);
        QDBusConnection::disconnectFromBus(connectionName);
    }

    void exactOwnerAndReadyStoreControlTheProductionHandoff()
    {
        AccountsClient accounts(clientBus_, [](const QUrl &) { return false; });
        CalendarController calendar;
        CalendarAccountsHandoff handoff(&accounts, &calendar);

        QVERIFY(!handoff.authoritative());
        QCOMPARE(calendar.calendars().size(), 1);
        QVERIFY(accountSourceId(calendar).isEmpty());
        accounts.setActive(true);
        QTRY_VERIFY(handoff.authoritative());
        QTRY_COMPARE(calendar.calendars().size(), 2);
        QCOMPARE(accountSourceId(calendar), firstSource);
        QVERIFY(service_.snapshotCalls > 0);

        // An intact but unavailable store must disable authority without
        // replacing the last validated source projection with its empty view.
        service_.current = snapshot(false);
        QVERIFY(service_.publish(serviceBus_));
        QTRY_VERIFY(!handoff.authoritative());
        QCOMPARE(calendar.calendars().size(), 2);
        QCOMPARE(accountSourceId(calendar), firstSource);

        // A later authoritative snapshot replaces the complete source set.
        service_.current = snapshot(true, secondSource,
                                    QStringLiteral("p13-caldav.icloud.com"));
        QVERIFY(service_.publish(serviceBus_));
        QTRY_VERIFY(handoff.authoritative());
        QTRY_COMPARE(accountSourceId(calendar), secondSource);

        // Malformed state fails closed while downloaded-source identity remains.
        auto malformed = QJsonDocument::fromJson(service_.current.toUtf8()).object();
        malformed.insert(QStringLiteral("version"), 99);
        service_.current = encoded(malformed);
        QVERIFY(service_.publish(serviceBus_));
        QTRY_VERIFY(!handoff.authoritative());
        QCOMPARE(accountSourceId(calendar), secondSource);

        service_.current = snapshot(true);
        QVERIFY(service_.publish(serviceBus_));
        QTRY_VERIFY(handoff.authoritative());
        QTRY_COMPARE(calendar.calendars().size(), 1);
        QVERIFY(accountSourceId(calendar).isEmpty());

        service_.current = snapshot(true, firstSource);
        QVERIFY(service_.publish(serviceBus_));
        QTRY_COMPARE(accountSourceId(calendar), firstSource);
        QVERIFY(serviceBus_.unregisterService(serviceName));
        QTRY_VERIFY(!handoff.authoritative());
        QCOMPARE(accountSourceId(calendar), firstSource);
    }
};

QTEST_GUILESS_MAIN(AccountsHandoffTest)
#include "accounts_handoff_test.moc"
