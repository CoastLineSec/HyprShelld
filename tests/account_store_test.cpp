#include "accountsd/account_store.h"

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QTemporaryDir>
#include <QTest>
#include <QUuid>
#include <sys/stat.h>
#include <unistd.h>

using namespace HyprShelld::Accounts;

class AccountStoreTest final : public QObject {
    Q_OBJECT
    static AccountRecord record(const QString &identity = QStringLiteral("person")) {
        return {QUuid::createUuid().toString(QUuid::WithoutBraces), QStringLiteral("nextcloud"),
            QStringLiteral("https://cloud.example.test/nextcloud"), identity, QStringLiteral("Example Person"),
            QUuid::createUuid().toString(QUuid::WithoutBraces),
            QDateTime::fromString(QStringLiteral("2026-09-16T13:10:05.123Z"), Qt::ISODateWithMs), false};
    }
    static QByteArray read(const QString &path) {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) return {};
        return file.readAll();
    }
    static CalendarConnection calendarConnection(const QString &server, const QString &principal,
                                                 const QString &generation) {
        return {server, principal, server + "/calendars/person/",
            {{server + "/calendars/person/work/", "Work"}}, generation,
            QDateTime::fromString("2026-09-20T13:10:05.123Z", Qt::ISODateWithMs)};
    }
    static AccountRecord calendarRecord(const QString &provider, const QString &server) {
        auto result = record();
        result.providerId = provider;
        result.server = server;
        result.identity = server + "/principals/person/";
        result.calendar = calendarConnection(server, result.identity, result.credentialGeneration);
        return result;
    }
    static bool write(const QString &path, const QByteArray &bytes) {
        QFile file(path);
        return file.open(QIODevice::WriteOnly) && file.setPermissions(QFile::ReadOwner | QFile::WriteOwner)
            && file.write(bytes) == bytes.size();
    }
private slots:
    void missingReadDoesNotCreateAnything() {
        QTemporaryDir directory;
        const auto path = directory.filePath(QStringLiteral("new/accounts/accounts.json"));
        const AccountStore store(path);
        QCOMPARE(store.load().status, StoreStatus::Ready);
        QVERIFY(store.load().snapshot.accounts.isEmpty());
        QVERIFY(!QFile::exists(directory.filePath(QStringLiteral("new"))));
    }
    void roundTripPrivateAtomicAndRestart() {
        QTemporaryDir directory;
        const auto path = directory.filePath(QStringLiteral("accounts/accounts.json"));
        const AccountStore store(path);
        AccountSnapshot snapshot {{record()}, {}};
        snapshot.pendingCleanup.append({snapshot.accounts[0].id, QUuid::createUuid().toString(QUuid::WithoutBraces)});
        QCOMPARE(store.save(snapshot), StoreStatus::Ready);
        QCOMPARE(AccountStore(path).load().snapshot, snapshot);
        struct stat fileState {}, directoryState {};
        QVERIFY(::stat(QFile::encodeName(path).constData(), &fileState) == 0);
        QVERIFY(::stat(QFile::encodeName(directory.filePath(QStringLiteral("accounts"))).constData(), &directoryState) == 0);
        QCOMPARE(fileState.st_mode & 0777, mode_t(0600));
        QCOMPARE(directoryState.st_mode & 0777, mode_t(0700));
        const auto oldInode = fileState.st_ino;
        snapshot.accounts[0].removalPending = true;
        QCOMPARE(store.save(snapshot), StoreStatus::Ready);
        QVERIFY(::stat(QFile::encodeName(path).constData(), &fileState) == 0);
        QVERIFY(fileState.st_ino != oldInode);
        QCOMPARE(AccountStore(path).load().snapshot, snapshot);
        const auto bytes = read(path);
        QVERIFY(!bytes.contains("password"));
        QVERIFY(!bytes.contains("loginName"));
        QVERIFY(!bytes.contains("token"));
    }
    void preservesDamagedAndFutureFiles_data() {
        QTest::addColumn<QByteArray>("bytes");
        QTest::addColumn<StoreStatus>("status");
        QTest::newRow("empty") << QByteArray() << StoreStatus::Invalid;
        QTest::newRow("malformed") << QByteArray("{bad}") << StoreStatus::Invalid;
        QTest::newRow("unknown-field") << QByteArray(R"({"version":1,"accounts":[],"pendingCleanup":[],"token":"sentinel"})") << StoreStatus::Invalid;
        QTest::newRow("duplicate") << QByteArray(R"({"version":1,"accounts":[],"accounts":[],"pendingCleanup":[]})") << StoreStatus::Invalid;
        QTest::newRow("future") << QByteArray(R"({"version":6,"futureRecords":[]})") << StoreStatus::Unsupported;
        QTest::newRow("fractional") << QByteArray(R"({"version":1.5,"accounts":[],"pendingCleanup":[]})") << StoreStatus::Invalid;
        QTest::newRow("oversized") << QByteArray(256 * 1024 + 1, ' ') << StoreStatus::Invalid;
    }
    void preservesDamagedAndFutureFiles() {
        QFETCH(QByteArray, bytes);
        QFETCH(StoreStatus, status);
        QTemporaryDir directory;
        const auto path = directory.filePath(QStringLiteral("accounts.json"));
        QVERIFY(write(path, bytes));
        const AccountStore store(path);
        QCOMPARE(store.load().status, status);
        QCOMPARE(store.save({{record()}, {}}), status);
        QCOMPARE(read(path), bytes);
    }
    void rejectsUnsafePathsWithoutChangingTargets() {
        QTemporaryDir directory;
        const auto target = directory.filePath(QStringLiteral("target"));
        QVERIFY(write(target, "preserve"));
        const auto path = directory.filePath(QStringLiteral("accounts.json"));
        QVERIFY(QFile::link(target, path));
        QCOMPARE(AccountStore(path).load().status, StoreStatus::UnsafePath);
        QCOMPARE(AccountStore(path).save({}), StoreStatus::UnsafePath);
        QCOMPARE(read(target), QByteArray("preserve"));
        QVERIFY(QFile::remove(path));
        QVERIFY(::link(QFile::encodeName(target).constData(), QFile::encodeName(path).constData()) == 0);
        QCOMPARE(AccountStore(path).load().status, StoreStatus::UnsafePath);
        QCOMPARE(AccountStore(path).save({}), StoreStatus::UnsafePath);
        QVERIFY(QFile::remove(path));
        QVERIFY(::mkfifo(QFile::encodeName(path).constData(), 0600) == 0);
        QCOMPARE(AccountStore(path).load().status, StoreStatus::UnsafePath);
        QCOMPARE(AccountStore(path).save({}), StoreStatus::UnsafePath);
        QVERIFY(QFile::remove(path));
        const auto alias = directory.filePath(QStringLiteral("alias"));
        QVERIFY(QFile::link(directory.path(), alias));
        QCOMPARE(AccountStore(alias + QStringLiteral("/accounts.json")).save({}), StoreStatus::UnsafePath);
        QVERIFY(!QFile::exists(path));
        QCOMPARE(AccountStore(QStringLiteral("relative/accounts.json")).save({}), StoreStatus::UnsafePath);
    }
    void rejectsPublicPermissionsWithoutRepairingThem() {
        QTemporaryDir directory;
        const auto path = directory.filePath(QStringLiteral("accounts.json"));
        const AccountStore store(path);
        QCOMPARE(store.save({}), StoreStatus::Ready);
        QVERIFY(QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner | QFile::ReadOther));
        QCOMPARE(store.load().status, StoreStatus::UnsafePath);
        QCOMPARE(store.save({}), StoreStatus::UnsafePath);
        QVERIFY(QFile::permissions(path).testFlag(QFile::ReadOther));
        QVERIFY(QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner));
        QVERIFY(QFile::setPermissions(directory.path(), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner | QFile::ReadOther));
        QCOMPARE(store.load().status, StoreStatus::UnsafePath);
        QVERIFY(QFile::setPermissions(directory.path(), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
    }
    void strictRecordsAndBounds() {
        const auto good = record();
        QVERIFY(validAccountSnapshot({{good}, {}}));
        for (const QString &server : {QStringLiteral("http://cloud.test"), QStringLiteral("https://a:b@cloud.test"),
                QStringLiteral("https://cloud.test/?secret=yes"), QStringLiteral("https://cloud.test/#secret"),
                QStringLiteral("https://cloud.test/"), QStringLiteral("https://cloud.test:443"),
                QStringLiteral("https://cloud.test/a/../b")}) {
            auto invalid = good; invalid.server = server;
            QVERIFY(!validAccountSnapshot({{invalid}, {}}));
        }
        auto invalid = good; invalid.id = QStringLiteral("../outside");
        QVERIFY(!validAccountSnapshot({{invalid}, {}}));
        invalid = good; invalid.providerId = QStringLiteral("google");
        QVERIFY(!validAccountSnapshot({{invalid}, {}}));
        invalid = good; invalid.identity += u'\n';
        QVERIFY(!validAccountSnapshot({{invalid}, {}}));
        invalid = good; invalid.displayName = QString(257, u'x');
        QVERIFY(!validAccountSnapshot({{invalid}, {}}));
        invalid = good; invalid.lastCheckedUtc = {};
        QVERIFY(!validAccountSnapshot({{invalid}, {}}));
        QVERIFY(!validAccountSnapshot({{good, good}, {}}));
        invalid = record();
        QVERIFY(!validAccountSnapshot({{good, invalid}, {}}));
        invalid.server = QStringLiteral("https://another.example.test");
        QVERIFY(validAccountSnapshot({{good, invalid}, {}}));
        AccountSnapshot many;
        for (int i = 0; i < 32; ++i) many.accounts.append(record(QString::number(i)));
        QVERIFY(validAccountSnapshot(many));
        many.accounts.append(record(QStringLiteral("overflow")));
        QVERIFY(!validAccountSnapshot(many));
        many.accounts.clear();
        many.accounts.append(good);
        for (int i = 0; i < 128; ++i) many.pendingCleanup.append({good.id, QUuid::createUuid().toString(QUuid::WithoutBraces)});
        QVERIFY(validAccountSnapshot(many));
        many.pendingCleanup.append(many.pendingCleanup[0]);
        QVERIFY(!validAccountSnapshot(many));
        QVERIFY(!validAccountSnapshot({{}, {{good.id, QUuid::createUuid().toString(QUuid::WithoutBraces)}}}));
        QVERIFY(!validAccountSnapshot({{good}, {{good.id, good.credentialGeneration}}}));
    }
    void malformedRecordCannotOverwritePriorSnapshot() {
        QTemporaryDir directory;
        const AccountStore store(directory.filePath(QStringLiteral("accounts.json")));
        const AccountSnapshot good {{record()}, {}};
        QCOMPARE(store.save(good), StoreStatus::Ready);
        auto bad = good;
        bad.accounts[0].id.clear();
        QCOMPARE(store.save(bad), StoreStatus::Invalid);
        QCOMPARE(store.load().snapshot, good);
        auto object = QJsonDocument::fromJson(read(store.path())).object();
        object[QStringLiteral("pendingCleanup")] = QStringLiteral("wrong");
        QVERIFY(write(store.path(), QJsonDocument(object).toJson()));
        QCOMPARE(store.load().status, StoreStatus::Invalid);
    }
    void legacyNextcloudReadIsUnchangedAndUpgradePreservesRecords() {
        QTemporaryDir directory;
        const AccountStore store(directory.filePath("accounts.json"));
        const AccountSnapshot snapshot{{record()}, {}};
        QCOMPARE(store.save(snapshot), StoreStatus::Ready);
        auto legacy = QJsonDocument::fromJson(read(store.path())).object();
        auto oldRecord = legacy["accounts"].toArray()[0].toObject();
        oldRecord.remove("clientId"); oldRecord.remove("grantedScopes"); oldRecord.remove("emailVerified");
        oldRecord.remove("renewalPending");
        oldRecord.remove("calendar");
        oldRecord.remove("calendarSharing"); legacy.remove("calendarSources");
        legacy["version"] = 1;
        legacy["accounts"] = QJsonArray{oldRecord};
        const auto bytes = QJsonDocument(legacy).toJson(QJsonDocument::Compact);
        QVERIFY(write(store.path(), bytes));
        QCOMPARE(store.load().snapshot, snapshot);
        QCOMPARE(read(store.path()), bytes);
        QCOMPARE(store.save(snapshot), StoreStatus::Ready);
        QCOMPARE(QJsonDocument::fromJson(read(store.path())).object()["version"].toInt(), 5);
        QCOMPARE(store.load().snapshot, snapshot);
    }
    void microsoftTenantAndRegistrationArePartOfIdentity() {
        auto account = record("pairwise-subject");
        account.providerId = "microsoft";
        account.server = "https://login.microsoftonline.com/9188040d-6c67-4c5b-b112-36a304b66dad/v2.0";
        account.clientId = "11111111-2222-3333-4444-555555555555";
        account.grantedScopes = {"openid", "profile", "email"};
        account.displayName = "same@example.test";
        QTemporaryDir directory;
        const AccountStore store(directory.filePath("accounts.json"));
        AccountSnapshot snapshot{{record(), account}, {}};
        QCOMPARE(store.save(snapshot), StoreStatus::Ready);
        QCOMPARE(store.load().snapshot, snapshot);
        auto second = account;
        second.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        second.credentialGeneration = QUuid::createUuid().toString(QUuid::WithoutBraces);
        snapshot.accounts.append(second);
        QVERIFY(!validAccountSnapshot(snapshot));
        snapshot.accounts.last().server = "https://login.microsoftonline.com/aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee/v2.0";
        QVERIFY(validAccountSnapshot(snapshot));
        snapshot.accounts.last().server = account.server;
        snapshot.accounts.last().clientId = "aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee";
        QVERIFY(validAccountSnapshot(snapshot));
        for (const auto &issuer : {"https://login.microsoftonline.com/common/v2.0",
                "https://login.microsoftonline.com/00000000-0000-0000-0000-000000000000/v2.0",
                "https://login.microsoftonline.com/9188040d-6c67-4c5b-b112-36a304b66dad/v2.0/",
                "https://login.microsoftonline.com.evil.test/9188040d-6c67-4c5b-b112-36a304b66dad/v2.0",
                "https://login.microsoftonline.us/9188040d-6c67-4c5b-b112-36a304b66dad/v2.0"}) {
            auto invalid = account; invalid.server = QString::fromLatin1(issuer);
            QVERIFY(!validAccountSnapshot({{invalid}, {}}));
        }
        for (const auto &scope : {"User.Read", "Mail.Read", "offline_access", ".default"}) {
            auto invalid = account; invalid.grantedScopes.append(QString::fromLatin1(scope));
            QVERIFY(!validAccountSnapshot({{invalid}, {}}));
        }
        auto invalid = account; invalid.emailVerified = true;
        QVERIFY(!validAccountSnapshot({{invalid}, {}}));
        invalid = account; invalid.clientId = "synthetic.apps.googleusercontent.com";
        QVERIFY(!validAccountSnapshot({{invalid}, {}}));
        invalid = account; invalid.identity = QString(256, u'x');
        QVERIFY(!validAccountSnapshot({{invalid}, {}}));
    }
    void fastmailIdentityScopeAndRenewalMarkerRoundTrip() {
        auto account = record("u-personal_123");
        account.providerId = "fastmail";
        account.server = "https://api.fastmail.com";
        account.clientId = "synthetic-fastmail-client";
        account.grantedScopes = {"urn:ietf:params:jmap:core"};
        QTemporaryDir directory;
        const AccountStore store(directory.filePath("accounts.json"));
        AccountSnapshot snapshot{{record(), account}, {}};
        QCOMPARE(store.save(snapshot), StoreStatus::Ready);
        QCOMPARE(store.load().snapshot, snapshot);
        snapshot.accounts[1].renewalPending = true;
        QCOMPARE(store.save(snapshot), StoreStatus::Ready);
        QCOMPARE(AccountStore(store.path()).load().snapshot, snapshot);
        auto invalid = account; invalid.identity = "email@example.test";
        QVERIFY(!validAccountSnapshot({{invalid}, {}}));
        invalid = account; invalid.identity = QString(256, u'x');
        QVERIFY(!validAccountSnapshot({{invalid}, {}}));
        invalid = account; invalid.grantedScopes.append("urn:ietf:params:jmap:mail");
        QVERIFY(!validAccountSnapshot({{invalid}, {}}));
        invalid = account; invalid.server += "/";
        QVERIFY(!validAccountSnapshot({{invalid}, {}}));
        invalid = account; invalid.emailVerified = true;
        QVERIFY(!validAccountSnapshot({{invalid}, {}}));
        invalid = account; invalid.clientId = "has whitespace";
        QVERIFY(!validAccountSnapshot({{invalid}, {}}));
        invalid = record(); invalid.renewalPending = true;
        QVERIFY(!validAccountSnapshot({{invalid}, {}}));
    }
    void versionTwoReadsWithoutWritingAndUpgradesLosslessly() {
        QTemporaryDir directory;
        const AccountStore store(directory.filePath("accounts.json"));
        const AccountSnapshot snapshot{{record()}, {}};
        QCOMPARE(store.save(snapshot), StoreStatus::Ready);
        auto legacy = QJsonDocument::fromJson(read(store.path())).object();
        auto oldRecord = legacy["accounts"].toArray()[0].toObject();
        oldRecord.remove("renewalPending");
        oldRecord.remove("calendar");
        oldRecord.remove("calendarSharing"); legacy.remove("calendarSources");
        legacy["version"] = 2;
        legacy["accounts"] = QJsonArray{oldRecord};
        const auto bytes = QJsonDocument(legacy).toJson(QJsonDocument::Compact);
        QVERIFY(write(store.path(), bytes));
        QCOMPARE(store.load().snapshot, snapshot);
        QCOMPARE(read(store.path()), bytes);
        QCOMPARE(store.save(snapshot), StoreStatus::Ready);
        QCOMPARE(store.load().snapshot, snapshot);
        QCOMPARE(QJsonDocument::fromJson(read(store.path())).object()["version"].toInt(), 5);
    }
    void versionThreeReadsWithoutWritingAndUpgradesLosslessly() {
        QTemporaryDir directory;
        const AccountStore store(directory.filePath("accounts.json"));
        const AccountSnapshot snapshot{{record()}, {}};
        QCOMPARE(store.save(snapshot), StoreStatus::Ready);
        auto legacy = QJsonDocument::fromJson(read(store.path())).object();
        auto oldRecord = legacy["accounts"].toArray()[0].toObject();
        oldRecord.remove("calendar");
        oldRecord.remove("calendarSharing"); legacy.remove("calendarSources");
        legacy["version"] = 3;
        legacy["accounts"] = QJsonArray{oldRecord};
        const auto bytes = QJsonDocument(legacy).toJson(QJsonDocument::Compact);
        QVERIFY(write(store.path(), bytes));
        QCOMPARE(store.load().snapshot, snapshot);
        QCOMPARE(read(store.path()), bytes);
        QCOMPARE(store.save(snapshot), StoreStatus::Ready);
        QCOMPARE(store.load().snapshot, snapshot);
        QCOMPARE(QJsonDocument::fromJson(read(store.path())).object()["version"].toInt(), 5);
    }
    void versionFourPreservesCalendarAndStartsSharingOff() {
        QTemporaryDir directory;
        const AccountStore store(directory.filePath("accounts.json"));
        const AccountSnapshot snapshot{{calendarRecord("caldav", "https://dav.example.test")}, {}};
        QCOMPARE(store.save(snapshot), StoreStatus::Ready);
        auto legacy = QJsonDocument::fromJson(read(store.path())).object();
        auto account = legacy["accounts"].toArray()[0].toObject();
        account.remove("calendarSharing"); legacy.remove("calendarSources");
        legacy["version"] = 4; legacy["accounts"] = QJsonArray{account};
        const auto bytes = QJsonDocument(legacy).toJson(QJsonDocument::Compact);
        QVERIFY(write(store.path(), bytes));
        QCOMPARE(store.load().snapshot, snapshot);
        QCOMPARE(read(store.path()), bytes);
    }
    void calendarBindingsAreExactAndRetainedAcrossAccountRemoval() {
        QTemporaryDir directory;
        const AccountStore store(directory.filePath("accounts.json"));
        auto account = calendarRecord("caldav", "https://dav.example.test");
        account.calendarSharing = true;
        CalendarSourceBinding binding{record().id, account.id, account.providerId, account.displayName, "Work",
            account.calendar->calendars[0].url, "person", account.calendar->principalUrl,
            account.calendar->credentialGeneration, "active:" + record().id, false, true};
        AccountSnapshot snapshot{{account}, {}, {binding}};
        QVERIFY(calendarBindingAuthorized(snapshot, binding));
        QCOMPARE(store.save(snapshot), StoreStatus::Ready);
        QCOMPARE(store.load().snapshot, snapshot);
        auto wrong = binding; wrong.credentialGeneration = record().id;
        QVERIFY(!calendarBindingAuthorized(snapshot, wrong));
        wrong = binding; wrong.url += "other/";
        QVERIFY(!calendarBindingAuthorized(snapshot, wrong));
        wrong = binding; wrong.principalUrl += "other/";
        QVERIFY(!calendarBindingAuthorized(snapshot, wrong));
        snapshot.accounts[0].calendarSharing = false;
        QVERIFY(!validAccountSnapshot(snapshot));
        snapshot.calendarSources[0].syncState = "paused:" + record().id;
        QVERIFY(validAccountSnapshot(snapshot));
        snapshot.calendarSources[0].retained = true;
        snapshot.accounts.clear();
        QCOMPARE(store.save(snapshot), StoreStatus::Ready);
        QCOMPARE(AccountStore(store.path()).load().snapshot, snapshot);
        QVERIFY(!calendarBindingAuthorized(snapshot, snapshot.calendarSources[0]));
        snapshot.calendarSources[0].syncState = binding.syncState;
        QVERIFY(!validAccountSnapshot(snapshot));
    }
    void calendarBindingsRejectInvalidAndDuplicateIdentity() {
        auto account = calendarRecord("caldav", "https://dav.example.test");
        CalendarSourceBinding binding{record().id, account.id, account.providerId, "Person", "Work",
            account.calendar->calendars[0].url, "person", account.calendar->principalUrl,
            account.calendar->credentialGeneration, "paused:" + record().id, false, true};
        AccountSnapshot snapshot{{account}, {}, {binding}};
        QVERIFY(validAccountSnapshot(snapshot));
        for (const auto &token : {"active:bad", "paused:bad", "off", "", "active:00000000-0000-0000-0000-000000000000"}) {
            snapshot.calendarSources[0].syncState = token; QVERIFY(!validAccountSnapshot(snapshot));
        }
        snapshot.calendarSources[0] = binding;
        snapshot.calendarSources.append(binding); QVERIFY(!validAccountSnapshot(snapshot));
        snapshot.calendarSources = {binding};
        snapshot.calendarSources[0].url = "http://dav.example.test/calendar/";
        QVERIFY(!validAccountSnapshot(snapshot));
        snapshot.calendarSources[0] = binding;
        snapshot.calendarSources[0].loginName = "other:person";
        QVERIFY(!validAccountSnapshot(snapshot));
        snapshot.calendarSources[0] = binding;
        snapshot.calendarSources[0].accountId = record().id;
        QVERIFY(!validAccountSnapshot(snapshot));
    }
    void calendarOnlyAccountsRequireQualifiedPrincipalAndSharedReference() {
        QTemporaryDir directory;
        const AccountStore store(directory.filePath("accounts.json"));
        const AccountSnapshot snapshot{{calendarRecord("icloud", "https://caldav.icloud.com"),
            calendarRecord("yahoo", "https://caldav.calendar.yahoo.com"),
            calendarRecord("fastmail", "https://caldav.fastmail.com"),
            calendarRecord("caldav", "https://dav.example.test")}, {}};
        QCOMPARE(store.save(snapshot), StoreStatus::Ready);
        QCOMPARE(AccountStore(store.path()).load().snapshot, snapshot);
        auto invalid = snapshot.accounts[0]; invalid.calendar.reset();
        QVERIFY(!validAccountSnapshot({{invalid}, {}}));
        invalid = snapshot.accounts[0]; invalid.identity = "person@example.test";
        QVERIFY(!validAccountSnapshot({{invalid}, {}}));
        invalid = snapshot.accounts[0]; invalid.calendar->credentialGeneration = record().credentialGeneration;
        QVERIFY(!validAccountSnapshot({{invalid}, {}}));
        invalid = snapshot.accounts[0]; invalid.grantedScopes = {"openid"};
        QVERIFY(!validAccountSnapshot({{invalid}, {}}));
        invalid = snapshot.accounts[0]; invalid.emailVerified = true;
        QVERIFY(!validAccountSnapshot({{invalid}, {}}));
        invalid = snapshot.accounts[2]; invalid.renewalPending = true;
        QVERIFY(!validAccountSnapshot({{invalid}, {}}));
        invalid = snapshot.accounts[0]; invalid.calendar->server = "https://attacker.test";
        QVERIFY(!validAccountSnapshot({{invalid}, {}}));
        invalid = snapshot.accounts[3]; invalid.calendar->principalUrl = "https://attacker.test/principal/";
        invalid.identity = invalid.calendar->principalUrl;
        QVERIFY(!validAccountSnapshot({{invalid}, {}}));
        invalid = snapshot.accounts[3]; invalid.calendar->calendars.append(invalid.calendar->calendars[0]);
        QVERIFY(!validAccountSnapshot({{invalid}, {}}));
        invalid = snapshot.accounts[3]; invalid.calendar->lastCheckedUtc = {};
        QVERIFY(!validAccountSnapshot({{invalid}, {}}));
    }
    void calendarPrincipalUsesTheDiscoveryUrlBound() {
        QTemporaryDir directory;
        AccountStore store(directory.filePath("private/accounts.json"));
        auto account = calendarRecord("caldav", "https://dav.example.test");
        account.identity = account.server + '/';
        account.identity += QString(4096 - account.identity.size(), u'a');
        account.calendar->principalUrl = account.identity;
        const AccountSnapshot saved{{account}, {}};
        QVERIFY(validAccountSnapshot(saved));
        QCOMPARE(store.save(saved), StoreStatus::Ready);
        QCOMPARE(store.load().snapshot, saved);
        account.identity += u'a';
        account.calendar->principalUrl = account.identity;
        QVERIFY(!validAccountSnapshot({{account}, {}}));
    }
    void attachedCalendarGrantIsIndependentAndProtectedFromCleanup() {
        auto nextcloud = record();
        nextcloud.calendar = calendarConnection(nextcloud.server, nextcloud.server + "/principals/person/",
                                                record().credentialGeneration);
        auto fastmail = record("u-personal_123");
        fastmail.providerId = "fastmail"; fastmail.server = "https://api.fastmail.com";
        fastmail.clientId = "synthetic-fastmail-client"; fastmail.grantedScopes = {"urn:ietf:params:jmap:core"};
        fastmail.calendar = calendarConnection("https://caldav.fastmail.com", "https://caldav.fastmail.com/principals/person/",
                                               record().credentialGeneration);
        QTemporaryDir directory;
        const AccountStore store(directory.filePath("accounts.json"));
        AccountSnapshot snapshot{{nextcloud, fastmail}, {}};
        QCOMPARE(store.save(snapshot), StoreStatus::Ready);
        QCOMPARE(store.load().snapshot, snapshot);
        snapshot.pendingCleanup = {{nextcloud.id, nextcloud.calendar->credentialGeneration}};
        QVERIFY(!validAccountSnapshot(snapshot));
        snapshot.pendingCleanup = {{fastmail.id, fastmail.calendar->credentialGeneration}};
        QVERIFY(!validAccountSnapshot(snapshot));
        snapshot.pendingCleanup = {{nextcloud.id, record().credentialGeneration}};
        QVERIFY(validAccountSnapshot(snapshot));
        auto invalid = nextcloud; invalid.calendar->credentialGeneration = invalid.credentialGeneration;
        QVERIFY(!validAccountSnapshot({{invalid}, {}}));
        invalid = nextcloud; invalid.calendar->server = "https://other.example.test";
        QVERIFY(!validAccountSnapshot({{invalid}, {}}));
        const auto duplicate = calendarRecord("fastmail", "https://caldav.fastmail.com");
        QVERIFY(!validAccountSnapshot({{fastmail, duplicate}, {}}));
        auto unrelated = calendarRecord("caldav", "https://dav.example.test");
        unrelated.displayName = fastmail.displayName;
        QVERIFY(validAccountSnapshot({{fastmail, unrelated}, {}}));
    }
    void calendarRegistryRejectsUnknownMissingAndWrongTypedFields() {
        QTemporaryDir directory;
        const AccountStore store(directory.filePath("accounts.json"));
        const AccountSnapshot snapshot{{calendarRecord("caldav", "https://dav.example.test")}, {}};
        QCOMPARE(store.save(snapshot), StoreStatus::Ready);
        const auto canonical = QJsonDocument::fromJson(read(store.path())).object();
        const auto account = canonical["accounts"].toArray()[0].toObject();
        const auto connection = account["calendar"].toObject();
        QList<QJsonValue> invalidValues{QJsonValue(), true, "wrong", QJsonArray{}};
        auto malformed = connection; malformed["password"] = "must-not-persist"; invalidValues.append(malformed);
        malformed = connection; malformed.remove("principalUrl"); invalidValues.append(malformed);
        malformed = connection; malformed["calendars"] = "wrong"; invalidValues.append(malformed);
        malformed = connection; malformed["credentialGeneration"] = 5; invalidValues.append(malformed);
        malformed = connection; malformed["lastCheckedUtc"] = "2026-09-20T13:10:05+00:00"; invalidValues.append(malformed);
        malformed = connection;
        malformed["calendars"] = QJsonArray{QJsonObject{{"url", "https://dav.example.test/c/"}, {"displayName", "Work"}, {"readOnly", false}}};
        invalidValues.append(malformed);
        for (const auto &invalid : invalidValues) {
            auto root = canonical; auto item = account; item["calendar"] = invalid;
            root["accounts"] = QJsonArray{item};
            const auto bytes = QJsonDocument(root).toJson(QJsonDocument::Compact);
            QVERIFY(write(store.path(), bytes));
            QCOMPARE(store.load().status, StoreStatus::Invalid);
            QCOMPARE(read(store.path()), bytes);
        }
        auto root = canonical; auto item = account; item.remove("calendar");
        root["accounts"] = QJsonArray{item};
        QVERIFY(write(store.path(), QJsonDocument(root).toJson()));
        QCOMPARE(store.load().status, StoreStatus::Invalid);
    }
    void googleIdentityRegistrationAndScopeIsolation() {
        auto google = record("subject-one");
        google.providerId = "google";
        google.server = "https://accounts.google.com";
        google.clientId = "synthetic-client.apps.googleusercontent.com";
        google.grantedScopes = {"openid", "email"};
        google.displayName = "same@example.test";
        google.emailVerified = true;
        QTemporaryDir directory;
        const AccountStore store(directory.filePath("accounts.json"));
        AccountSnapshot snapshot{{record(), google}, {}};
        QCOMPARE(store.save(snapshot), StoreStatus::Ready);
        QCOMPARE(store.load().snapshot, snapshot);
        auto sameEmail = google;
        sameEmail.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        sameEmail.credentialGeneration = QUuid::createUuid().toString(QUuid::WithoutBraces);
        snapshot.accounts.append(sameEmail);
        QVERIFY(!validAccountSnapshot(snapshot));
        snapshot.accounts.last().identity = "subject-two";
        QVERIFY(validAccountSnapshot(snapshot));
        snapshot.accounts.last().identity = google.identity;
        snapshot.accounts.last().clientId = "other-client.apps.googleusercontent.com";
        QVERIFY(validAccountSnapshot(snapshot));
        for (const auto &scope : {"profile", "https://www.googleapis.com/auth/drive", "offline_access"}) {
            auto invalid = google; invalid.grantedScopes.append(QString::fromLatin1(scope));
            QVERIFY(!validAccountSnapshot({{invalid}, {}}));
        }
        auto invalid = google; invalid.server = "https://attacker.example";
        QVERIFY(!validAccountSnapshot({{invalid}, {}}));
        invalid = google; invalid.clientId = "invalid-client";
        QVERIFY(!validAccountSnapshot({{invalid}, {}}));
        invalid = record(); invalid.emailVerified = true;
        QVERIFY(!validAccountSnapshot({{invalid}, {}}));
        invalid = google; invalid.identity = QString(256, u'x');
        QVERIFY(!validAccountSnapshot({{invalid}, {}}));
    }
};

QTEST_GUILESS_MAIN(AccountStoreTest)
#include "account_store_test.moc"
