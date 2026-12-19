#include "accountsd/drive_accounts.h"
#include "accountsd/webdav_types.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QTest>
#include <QUuid>

using namespace HyprShelld::Accounts;

class DriveAuthorizationTest final : public QObject {
    Q_OBJECT
    static QString uuid() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
    static AccountSnapshot fixture()
    {
        AccountSnapshot snapshot;
        const QString accountId = uuid(), grantId = uuid(), login = "user";
        const auto checked = QDateTime::currentDateTimeUtc();
        const QString server = "https://drive.example.test/nextcloud";
        snapshot.accounts.append({accountId, "nextcloud", server, "person", "Work", grantId, checked});
        snapshot.grants.append({grantId, accountId, "nextcloud-login", {accountId, uuid()}});
        ServiceConnection connection;
        connection.id = uuid();
        connection.accountId = accountId;
        connection.kind = "files";
        connection.adapter = "webdav";
        connection.grantIds = {grantId};
        connection.lastCheckedUtc = checked;
        connection.files = FilesServiceDetails{{HyprShelld::canonicalWebDavRoot("nextcloud", server, login), login},
            "Private root", {"1"}, {"GET", "PROPFIND"}};
        snapshot.serviceConnections.append(connection);
        return snapshot;
    }
    static QString revision(const DriveGrants &grants, const AccountSnapshot &snapshot)
    {
        return QJsonDocument::fromJson(grants.status(snapshot)).object()
            .value(snapshot.accounts.first().id).toObject().value("revision").toString();
    }

private slots:
    void optInAndRevocation()
    {
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        const auto path = temporary.filePath("accounts.json");
        const auto snapshot = fixture();
        QVERIFY(validAccountSnapshot(snapshot));
        QCOMPARE(AccountStore(path).save(snapshot), StoreStatus::Ready);
        DriveGrants grants(path);
        QCOMPARE(grants.list(snapshot), "[]");
        const auto id = snapshot.accounts.first().id;
        const auto connection = snapshot.serviceConnections.first().id;
        const auto receipt = revision(grants, snapshot);
        QVERIFY(!receipt.isEmpty());
        QVERIFY(!grants.setVisible(snapshot, id, "stale", true));
        QVERIFY(grants.setVisible(snapshot, id, receipt, true));
        QVERIFY(!grants.setVisible(snapshot, id, receipt, false));
        DriveGrants restored(path);
        const auto list = restored.list(snapshot);
        const auto row = QJsonDocument::fromJson(list).array().first().toObject();
        QCOMPARE(row.value("name").toString(), "Work");
        QCOMPARE(row.value("id").toString(), connection);
        QCOMPARE(row.size(), 6);
        const auto generation = row.value("generation").toString();
        QVERIFY(restored.permits(snapshot, connection, generation, "list"));
        QVERIFY(restored.permits(snapshot, connection, generation, "upload"));
        QVERIFY(!restored.permits(snapshot, connection, generation, "execute"));
        QVERIFY(!restored.permits(snapshot, id, generation, "download"));
        const auto visibleData = list + restored.status(snapshot) + AccountStore(path).loadDriveGrants().second;
        QVERIFY(!visibleData.contains("drive.example.test"));
        QVERIFY(!visibleData.contains("Private root"));
        QVERIFY(!visibleData.contains(snapshot.grants.first().credential.generation.toUtf8()));
        QVERIFY(restored.setVisible(snapshot, id, revision(restored, snapshot), false));
        QCOMPARE(DriveGrants(path).list(snapshot), "[]");
        QVERIFY(!restored.setVisible(snapshot, id, receipt, true));
        QVERIFY(restored.setVisible(snapshot, id, revision(restored, snapshot), true));
        QVERIFY(!restored.permits(snapshot, connection, generation, "delete"));
        QCOMPARE(AccountStore(path).load().snapshot, snapshot);
    }

    void replacementsAndDisconnects()
    {
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        const auto path = temporary.filePath("accounts.json");
        const auto snapshot = fixture();
        DriveGrants grants(path);
        QVERIFY(grants.setVisible(snapshot, snapshot.accounts.first().id, revision(grants, snapshot), true));
        auto latest = snapshot;
        latest.serviceConnections[0].files->quotaUsed = 123;
        QCOMPARE(grants.list(latest), grants.list(snapshot));
        latest.grants[0].credential.generation = uuid();
        QCOMPARE(grants.list(latest), "[]");
        latest = snapshot;
        latest.serviceConnections[0].files->endpoint.server += "sub/";
        QCOMPARE(grants.list(latest), "[]");
        latest = snapshot;
        latest.serviceConnections[0].files->endpoint.loginName = "other";
        QCOMPARE(grants.list(latest), "[]");
        latest = snapshot;
        latest.accounts[0].removalPending = true;
        QCOMPARE(grants.list(latest), "[]");
        latest = snapshot;
        latest.serviceConnections.clear();
        QCOMPARE(grants.list(latest), "[]");
        latest = snapshot;
        latest.accounts[0].providerId = "icloud";
        QCOMPARE(grants.status(latest), "{}");
        latest.accounts[0].providerId = "proton";
        QCOMPARE(grants.status(latest), "{}");
    }

    void onlyRenewalOfTheSameRootPreservesConsent()
    {
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        const auto path = temporary.filePath("accounts.json");
        DriveGrants grants(path);
        auto original = fixture();
        auto &account = original.accounts[0];
        account.providerId = "microsoft";
        auto &connection = original.serviceConnections[0];
        connection.files.reset();
        connection.registered = RegisteredServiceDetails{"drive", "Drive", {"read", "write"}};
        connection.adapter = "microsoft-graph-files";
        original.grants[0].authType = "microsoft-service-oauth";
        QVERIFY(grants.setVisible(original, account.id, revision(grants, original), true));
        auto renewed = original;
        renewed.grants[0].credential.generation = uuid();
        QCOMPARE(grants.list(renewed), "[]");
        grants.renew(original, renewed, account.id);
        QVERIFY(grants.list(renewed) != "[]");
        QCOMPARE(DriveGrants(path).list(renewed), grants.list(renewed));
        auto other = renewed;
        other.serviceConnections[0].registered->resourceId = "other";
        grants.renew(renewed, other, account.id);
        QCOMPARE(grants.list(other), "[]");
    }

    void invalidOrUnsafeRegistryDeniesAll()
    {
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        const auto path = temporary.filePath("accounts.json");
        const auto snapshot = fixture();
        const auto receipt = revision(DriveGrants(path), snapshot);
        QCOMPARE(AccountStore(path).saveDriveGrants(R"({"version":1,"drives":{},"drives":{}})"), StoreStatus::Ready);
        DriveGrants bad(path);
        QVERIFY(bad.list(snapshot).isEmpty());
        QVERIFY(!bad.setVisible(snapshot, snapshot.accounts.first().id, receipt, true));
        QVERIFY(QFile::setPermissions(temporary.filePath("drives.json"), QFile::ReadOwner | QFile::ReadGroup));
        QVERIFY(DriveGrants(path).status(snapshot).isEmpty());
    }
};

QTEST_GUILESS_MAIN(DriveAuthorizationTest)

#include "drive_authorization_test.moc"
