#include "accountsd/account_store.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>
#include <QUuid>
#include <sys/stat.h>
#include <unistd.h>

using namespace HyprShelld::Accounts;

class AccountStoreTest final : public QObject {
    Q_OBJECT

    static QString uuid() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
    static QDateTime checked() {
        return QDateTime::fromString(QStringLiteral("2026-09-20T13:10:05.123Z"), Qt::ISODateWithMs);
    }
    static QByteArray read(const QString &path) {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) return {};
        return file.readAll();
    }
    static bool write(const QString &path, const QByteArray &bytes) {
        QFile file(path);
        return file.open(QIODevice::WriteOnly) && file.setPermissions(QFile::ReadOwner | QFile::WriteOwner)
            && file.write(bytes) == bytes.size();
    }
    static AccountSnapshot nextcloud(const QString &identity = QStringLiteral("person")) {
        AccountSnapshot result;
        const QString accountId = uuid();
        const QString grantId = uuid();
        result.accounts.append({accountId, QStringLiteral("nextcloud"),
            QStringLiteral("https://cloud.example.test/nextcloud"), identity,
            QStringLiteral("Example Person"), grantId, checked(), false, false});
        result.grants.append({grantId, accountId, QStringLiteral("nextcloud-login"),
            {accountId, uuid()}, {}, {}, false});
        return result;
    }
    static void attachCalendar(AccountSnapshot &snapshot, bool enabled = false, bool source = false) {
        auto &account = snapshot.accounts[0];
        const QString grantId = uuid();
        const QString connectionId = uuid();
        const QString server = account.providerId == QStringLiteral("fastmail")
            ? QStringLiteral("https://caldav.fastmail.com") : account.server;
        const QString principal = server + QStringLiteral("/principals/person/");
        const QString calendarUrl = server + QStringLiteral("/calendars/person/work/");
        snapshot.grants.append({grantId, account.id, QStringLiteral("caldav-password"),
            {account.id, uuid()}, {}, {}, false});
        snapshot.serviceConnections.append({connectionId, account.id, QStringLiteral("calendar"),
            QStringLiteral("caldav"), {grantId}, server, principal,
            server + QStringLiteral("/calendars/person/"), {{calendarUrl, QStringLiteral("Work")}}, checked()});
        QList<CalendarSourceBinding> sources;
        if (source) {
            sources.append({uuid(), account.id, account.providerId, account.displayName, QStringLiteral("Work"),
                calendarUrl, QStringLiteral("person"), principal,
                snapshot.grants.last().credential.generation,
                (enabled ? QStringLiteral("active:") : QStringLiteral("paused:")) + uuid(), false, true});
        }
        snapshot.consumerBindings.append({uuid(), account.id, connectionId,
            QStringLiteral("eds-calendar"), enabled, sources});
    }
    static AccountSnapshot calendarOnly(const QString &provider = QStringLiteral("caldav"),
                                        const QString &server = QStringLiteral("https://dav.example.test")) {
        AccountSnapshot result;
        const QString accountId = uuid();
        const QString grantId = uuid();
        const QString connectionId = uuid();
        const QString principal = server + QStringLiteral("/principals/person/");
        const QString calendarUrl = server + QStringLiteral("/calendars/person/work/");
        result.accounts.append({accountId, provider, server, principal, QStringLiteral("Person"),
            grantId, checked(), false, false});
        result.grants.append({grantId, accountId, QStringLiteral("caldav-password"),
            {accountId, uuid()}, {}, {}, false});
        result.serviceConnections.append({connectionId, accountId, QStringLiteral("calendar"),
            QStringLiteral("caldav"), {grantId}, server, principal,
            server + QStringLiteral("/calendars/person/"), {{calendarUrl, QStringLiteral("Work")}}, checked()});
        result.consumerBindings.append({uuid(), accountId, connectionId,
            QStringLiteral("eds-calendar"), false, {}});
        return result;
    }
    static QJsonObject legacyCalendar(const QString &server, const QString &principal,
                                      const QString &generation) {
        return {{QStringLiteral("server"), server}, {QStringLiteral("principalUrl"), principal},
            {QStringLiteral("calendarHomeUrl"), server + QStringLiteral("/calendars/person/")},
            {QStringLiteral("calendars"), QJsonArray{QJsonObject{
                {QStringLiteral("url"), server + QStringLiteral("/calendars/person/work/")},
                {QStringLiteral("displayName"), QStringLiteral("Work")}}}},
            {QStringLiteral("credentialGeneration"), generation},
            {QStringLiteral("lastCheckedUtc"), QStringLiteral("2026-09-20T13:10:05.123Z")}};
    }
    static QJsonObject legacyNextcloud(const QString &accountId, const QString &generation,
                                       const QJsonValue &calendar = QJsonValue::Null,
                                       bool sharing = false) {
        return {{QStringLiteral("id"), accountId}, {QStringLiteral("providerId"), QStringLiteral("nextcloud")},
            {QStringLiteral("server"), QStringLiteral("https://cloud.example.test/nextcloud")},
            {QStringLiteral("identity"), QStringLiteral("person")},
            {QStringLiteral("displayName"), QStringLiteral("Example Person")},
            {QStringLiteral("credentialGeneration"), generation},
            {QStringLiteral("lastCheckedUtc"), QStringLiteral("2026-09-20T13:10:05.123Z")},
            {QStringLiteral("removalPending"), false}, {QStringLiteral("clientId"), QString()},
            {QStringLiteral("grantedScopes"), QJsonArray{}}, {QStringLiteral("emailVerified"), false},
            {QStringLiteral("renewalPending"), false}, {QStringLiteral("calendar"), calendar},
            {QStringLiteral("calendarSharing"), sharing}};
    }
    static QJsonObject legacySource(const QString &sourceUid, const QString &accountId,
                                    const QString &providerId, const QString &server,
                                    const QString &principal, const QString &generation,
                                    bool retained, bool active) {
        return {{QStringLiteral("sourceUid"), sourceUid}, {QStringLiteral("accountId"), accountId},
            {QStringLiteral("providerId"), providerId}, {QStringLiteral("accountName"), QStringLiteral("Person")},
            {QStringLiteral("displayName"), QStringLiteral("Work")},
            {QStringLiteral("url"), server + QStringLiteral("/calendars/person/work/")},
            {QStringLiteral("loginName"), QStringLiteral("person")},
            {QStringLiteral("principalUrl"), principal},
            {QStringLiteral("credentialGeneration"), generation},
            {QStringLiteral("syncState"), (active ? QStringLiteral("active:") : QStringLiteral("paused:")) + uuid()},
            {QStringLiteral("retained"), retained}, {QStringLiteral("published"), true}};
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

    void roundTripVersionSixIsPrivateAtomicAndSecretFree() {
        QTemporaryDir directory;
        const auto path = directory.filePath(QStringLiteral("accounts/accounts.json"));
        const AccountStore store(path);
        auto snapshot = nextcloud();
        snapshot.cleanupRecords.append({QStringLiteral("vault-credential"),
            {snapshot.accounts[0].id, uuid()}});
        QCOMPARE(store.save(snapshot), StoreStatus::Ready);
        QCOMPARE(AccountStore(path).load().snapshot, snapshot);
        const auto root = QJsonDocument::fromJson(read(path)).object();
        QCOMPARE(root.value(QStringLiteral("version")).toInt(), 6);
        QVERIFY(root.contains(QStringLiteral("grants")));
        QVERIFY(root.contains(QStringLiteral("serviceConnections")));
        QVERIFY(root.contains(QStringLiteral("consumerBindings")));
        QVERIFY(root.contains(QStringLiteral("cleanupRecords")));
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
        const auto bytes = read(path);
        QVERIFY(!bytes.contains("password"));
        QVERIFY(!bytes.contains("accessToken"));
        QVERIFY(!bytes.contains("refreshToken"));
    }

    void preservesDamagedAndFutureFiles_data() {
        QTest::addColumn<QByteArray>("bytes");
        QTest::addColumn<StoreStatus>("status");
        QTest::newRow("empty") << QByteArray() << StoreStatus::Invalid;
        QTest::newRow("malformed") << QByteArray("{bad}") << StoreStatus::Invalid;
        QTest::newRow("unknown-field")
            << QByteArray(R"({"version":1,"accounts":[],"pendingCleanup":[],"token":"sentinel"})")
            << StoreStatus::Invalid;
        QTest::newRow("duplicate")
            << QByteArray(R"({"version":1,"accounts":[],"accounts":[],"pendingCleanup":[]})")
            << StoreStatus::Invalid;
        QTest::newRow("future") << QByteArray(R"({"version":7,"futureRecords":[]})")
                                << StoreStatus::Unsupported;
        QTest::newRow("fractional")
            << QByteArray(R"({"version":1.5,"accounts":[],"pendingCleanup":[]})")
            << StoreStatus::Invalid;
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
        QCOMPARE(store.save(nextcloud()), status);
        QCOMPARE(read(path), bytes);
    }

    void rejectsUnsafePathsAndPublicPermissions() {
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
        QVERIFY(QFile::remove(path));
        QVERIFY(::mkfifo(QFile::encodeName(path).constData(), 0600) == 0);
        QCOMPARE(AccountStore(path).load().status, StoreStatus::UnsafePath);
        QVERIFY(QFile::remove(path));
        QCOMPARE(AccountStore(QStringLiteral("relative/accounts.json")).save({}), StoreStatus::UnsafePath);

        const AccountStore store(path);
        QCOMPARE(store.save({}), StoreStatus::Ready);
        QVERIFY(QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner | QFile::ReadOther));
        QCOMPARE(store.load().status, StoreStatus::UnsafePath);
        QCOMPARE(store.save({}), StoreStatus::UnsafePath);
        QVERIFY(QFile::permissions(path).testFlag(QFile::ReadOther));
    }

    void normalizedGraphValidationIsStrict() {
        auto snapshot = nextcloud();
        QVERIFY(validAccountSnapshot(snapshot));
        auto invalid = snapshot;
        invalid.accounts[0].primaryGrantId = uuid();
        QVERIFY(!validAccountSnapshot(invalid));
        invalid = snapshot;
        invalid.grants[0].credential.accountId = uuid();
        QVERIFY(!validAccountSnapshot(invalid));
        invalid = snapshot;
        invalid.grants[0].authType = QStringLiteral("mail-oauth");
        QVERIFY(!validAccountSnapshot(invalid));
        invalid = snapshot;
        invalid.accounts.append(invalid.accounts[0]);
        QVERIFY(!validAccountSnapshot(invalid));
        invalid = snapshot;
        invalid.grants.append(invalid.grants[0]);
        QVERIFY(!validAccountSnapshot(invalid));
        invalid = snapshot;
        invalid.cleanupRecords.append({QStringLiteral("vault-credential"), invalid.grants[0].credential});
        QVERIFY(!validAccountSnapshot(invalid));
        invalid = snapshot;
        invalid.cleanupRecords.append({QStringLiteral("remote-revoke"),
            {invalid.accounts[0].id, uuid()}});
        QVERIFY(!validAccountSnapshot(invalid));
        invalid = snapshot;
        invalid.grants[0].grantedScopes = {QStringLiteral("Mail.Read")};
        QVERIFY(!validAccountSnapshot(invalid));
    }

    void providerIdentityAndScopeRulesRemainExact() {
        auto google = nextcloud();
        google.accounts[0].providerId = QStringLiteral("google");
        google.accounts[0].server = QStringLiteral("https://accounts.google.com");
        google.accounts[0].identity = QStringLiteral("subject-one");
        google.accounts[0].emailVerified = true;
        google.grants[0].authType = QStringLiteral("google-oauth");
        google.grants[0].clientId = QStringLiteral("synthetic-client.apps.googleusercontent.com");
        google.grants[0].grantedScopes = {QStringLiteral("openid"), QStringLiteral("email")};
        QVERIFY(validAccountSnapshot(google));
        auto invalid = google;
        invalid.grants[0].grantedScopes.append(QStringLiteral("https://www.googleapis.com/auth/drive"));
        QVERIFY(!validAccountSnapshot(invalid));

        auto microsoft = nextcloud();
        microsoft.accounts[0].providerId = QStringLiteral("microsoft");
        microsoft.accounts[0].server = QStringLiteral(
            "https://login.microsoftonline.com/9188040d-6c67-4c5b-b112-36a304b66dad/v2.0");
        microsoft.accounts[0].identity = QStringLiteral("pairwise-subject");
        microsoft.grants[0].authType = QStringLiteral("microsoft-oauth");
        microsoft.grants[0].clientId = QStringLiteral("11111111-2222-3333-4444-555555555555");
        microsoft.grants[0].grantedScopes = {
            QStringLiteral("openid"), QStringLiteral("profile"), QStringLiteral("email")};
        QVERIFY(validAccountSnapshot(microsoft));
        invalid = microsoft;
        invalid.accounts[0].server = QStringLiteral("https://login.microsoftonline.com/common/v2.0");
        QVERIFY(!validAccountSnapshot(invalid));

        auto fastmail = nextcloud();
        fastmail.accounts[0].providerId = QStringLiteral("fastmail");
        fastmail.accounts[0].server = QStringLiteral("https://api.fastmail.com");
        fastmail.accounts[0].identity = QStringLiteral("u-personal_123");
        fastmail.grants[0].authType = QStringLiteral("fastmail-oauth");
        fastmail.grants[0].clientId = QStringLiteral("synthetic-fastmail-client");
        fastmail.grants[0].grantedScopes = {QStringLiteral("urn:ietf:params:jmap:core")};
        fastmail.grants[0].renewalPending = true;
        QVERIFY(validAccountSnapshot(fastmail));
    }

    void v1ThroughV4MigrateWithoutWriting() {
        for (int version = 1; version <= 4; ++version) {
            QTemporaryDir directory;
            const AccountStore store(directory.filePath(QStringLiteral("accounts.json")));
            const QString accountId = uuid();
            const QString generation = uuid();
            auto account = legacyNextcloud(accountId, generation);
            if (version < 4) {
                account.remove(QStringLiteral("calendar"));
            } else {
                account[QStringLiteral("calendar")] = legacyCalendar(
                    QStringLiteral("https://cloud.example.test/nextcloud"),
                    QStringLiteral("https://cloud.example.test/nextcloud/principals/person/"), uuid());
            }
            account.remove(QStringLiteral("calendarSharing"));
            if (version < 3) account.remove(QStringLiteral("renewalPending"));
            if (version < 2) {
                account.remove(QStringLiteral("clientId"));
                account.remove(QStringLiteral("grantedScopes"));
                account.remove(QStringLiteral("emailVerified"));
            }
            const auto bytes = QJsonDocument(QJsonObject{{QStringLiteral("version"), version},
                {QStringLiteral("accounts"), QJsonArray{account}},
                {QStringLiteral("pendingCleanup"), QJsonArray{}}}).toJson(QJsonDocument::Compact);
            QVERIFY(write(store.path(), bytes));
            const auto loaded = store.load();
            QCOMPARE(loaded.status, StoreStatus::Ready);
            QCOMPARE(read(store.path()), bytes);
            QCOMPARE(loaded.snapshot.accounts.size(), 1);
            QCOMPARE(loaded.snapshot.grants.size(), version == 4 ? 2 : 1);
            QCOMPARE(loaded.snapshot.serviceConnections.size(), version == 4 ? 1 : 0);
            QCOMPARE(store.save(loaded.snapshot), StoreStatus::Ready);
            QCOMPARE(QJsonDocument::fromJson(read(store.path())).object()[QStringLiteral("version")].toInt(), 6);
            QCOMPARE(store.load().snapshot, loaded.snapshot);
        }
    }

    void v5MigrationIsLosslessDeterministicAndNonmutating() {
        QTemporaryDir directory;
        const AccountStore store(directory.filePath(QStringLiteral("accounts.json")));
        const QString accountId = uuid();
        const QString primaryGeneration = uuid();
        const QString calendarGeneration = uuid();
        const QString cleanupGeneration = uuid();
        const QString sourceUid = uuid();
        const QString orphanAccountId = uuid();
        const QString orphanSourceUid = uuid();
        const QString orphanGeneration = uuid();
        const QString server = QStringLiteral("https://cloud.example.test/nextcloud");
        const QString principal = server + QStringLiteral("/principals/person/");
        const QString orphanServer = QStringLiteral("https://orphan.example.test");
        const QString orphanPrincipal = orphanServer + QStringLiteral("/principals/person/");
        const auto account = legacyNextcloud(accountId, primaryGeneration,
            legacyCalendar(server, principal, calendarGeneration), true);
        const QJsonArray sources{
            legacySource(sourceUid, accountId, QStringLiteral("nextcloud"), server,
                         principal, calendarGeneration, false, true),
            legacySource(orphanSourceUid, orphanAccountId, QStringLiteral("caldav"), orphanServer,
                         orphanPrincipal, orphanGeneration, true, false)};
        const auto bytes = QJsonDocument(QJsonObject{{QStringLiteral("version"), 5},
            {QStringLiteral("accounts"), QJsonArray{account}},
            {QStringLiteral("pendingCleanup"), QJsonArray{QJsonObject{
                {QStringLiteral("accountId"), accountId},
                {QStringLiteral("generation"), cleanupGeneration}}}},
            {QStringLiteral("calendarSources"), sources}}).toJson(QJsonDocument::Compact);
        QVERIFY(write(store.path(), bytes));

        const auto first = store.load();
        QCOMPARE(first.status, StoreStatus::Ready);
        QCOMPARE(read(store.path()), bytes);
        const auto second = store.load();
        QCOMPARE(second.snapshot, first.snapshot);
        QCOMPARE(read(store.path()), bytes);
        QCOMPARE(first.snapshot.accounts.size(), 1);
        QCOMPARE(first.snapshot.grants.size(), 2);
        QCOMPARE(first.snapshot.serviceConnections.size(), 1);
        QCOMPARE(first.snapshot.consumerBindings.size(), 2);
        QCOMPARE(first.snapshot.cleanupRecords.size(), 1);
        const auto resolved = resolveAccount(first.snapshot, accountId);
        QVERIFY(resolved);
        QCOMPARE(resolved->credentialGeneration, primaryGeneration);
        QVERIFY(resolved->calendar);
        QCOMPARE(resolved->calendar->credentialGeneration, calendarGeneration);
        QVERIFY(resolved->calendarSharing);
        QCOMPARE(resolved->calendarSources.size(), 1);
        QCOMPARE(resolved->calendarSources[0].sourceUid, sourceUid);
        const auto *orphan = findCalendarBinding(first.snapshot, orphanAccountId);
        QVERIFY(orphan);
        QVERIFY(orphan->serviceConnectionId.isEmpty());
        QVERIFY(!orphan->enabled);
        QCOMPARE(orphan->sources[0].sourceUid, orphanSourceUid);
        QCOMPARE(orphan->sources[0].credentialGeneration, orphanGeneration);
        QCOMPARE(first.snapshot.cleanupRecords[0].credential.generation, cleanupGeneration);

        QCOMPARE(store.save(first.snapshot), StoreStatus::Ready);
        QCOMPARE(QJsonDocument::fromJson(read(store.path())).object()[QStringLiteral("version")].toInt(), 6);
        QCOMPARE(store.load().snapshot, first.snapshot);
    }

    void nearLimitVersionFiveMigrationHasNormalizedExpansionHeadroom() {
        QTemporaryDir directory;
        const AccountStore store(directory.filePath(QStringLiteral("accounts.json")));
        QJsonArray accounts;
        for (int accountIndex = 0; accountIndex < 32; ++accountIndex) {
            const QString accountId = uuid();
            const QString generation = uuid();
            const QString server = QStringLiteral("https://dav-%1.example.test").arg(accountIndex);
            const QString principal = server + QStringLiteral("/principals/person/");
            const QString home = server + QStringLiteral("/calendars/person/");
            QJsonArray calendars;
            for (int calendarIndex = 0; calendarIndex < 8; ++calendarIndex) {
                calendars.append(QJsonObject{
                    {QStringLiteral("url"), home + QString::number(calendarIndex) + u'/' + QString(750, u'a')},
                    {QStringLiteral("displayName"), QString(80, u'x')}});
            }
            auto account = legacyNextcloud(accountId, generation);
            account[QStringLiteral("providerId")] = QStringLiteral("caldav");
            account[QStringLiteral("server")] = server;
            account[QStringLiteral("identity")] = principal;
            account[QStringLiteral("calendar")] = QJsonObject{
                {QStringLiteral("server"), server}, {QStringLiteral("principalUrl"), principal},
                {QStringLiteral("calendarHomeUrl"), home}, {QStringLiteral("calendars"), calendars},
                {QStringLiteral("credentialGeneration"), generation},
                {QStringLiteral("lastCheckedUtc"), QStringLiteral("2026-09-20T13:10:05.123Z")}};
            accounts.append(account);
        }
        const auto legacyBytes = QJsonDocument(QJsonObject{{QStringLiteral("version"), 5},
            {QStringLiteral("accounts"), accounts}, {QStringLiteral("pendingCleanup"), QJsonArray{}},
            {QStringLiteral("calendarSources"), QJsonArray{}}}).toJson(QJsonDocument::Compact);
        QVERIFY(legacyBytes.size() > 248 * 1024);
        QVERIFY(legacyBytes.size() <= 256 * 1024);
        QVERIFY(write(store.path(), legacyBytes));

        const auto migrated = store.load();
        QCOMPARE(migrated.status, StoreStatus::Ready);
        QCOMPARE(read(store.path()), legacyBytes);
        QCOMPARE(migrated.snapshot.accounts.size(), 32);
        QCOMPARE(migrated.snapshot.grants.size(), 32);
        QCOMPARE(migrated.snapshot.serviceConnections.size(), 32);
        QCOMPARE(migrated.snapshot.consumerBindings.size(), 32);
        QCOMPARE(store.save(migrated.snapshot), StoreStatus::Ready);
        const auto normalizedBytes = read(store.path());
        QVERIFY(normalizedBytes.size() > 256 * 1024);
        QVERIFY(normalizedBytes.size() <= 512 * 1024);
        QCOMPARE(QJsonDocument::fromJson(normalizedBytes).object()[QStringLiteral("version")].toInt(), 6);
        QCOMPARE(store.load().snapshot, migrated.snapshot);
    }

    void schemaSpecificByteCeilingsRemainFinite() {
        QTemporaryDir directory;
        const auto path = directory.filePath(QStringLiteral("accounts.json"));
        const AccountStore store(path);

        auto oversizedLegacy = QJsonDocument(QJsonObject{{QStringLiteral("version"), 5},
            {QStringLiteral("accounts"), QJsonArray{}}, {QStringLiteral("pendingCleanup"), QJsonArray{}},
            {QStringLiteral("calendarSources"), QJsonArray{}}}).toJson(QJsonDocument::Compact);
        oversizedLegacy.insert(oversizedLegacy.size() - 1, QByteArray(256 * 1024, ' '));
        QVERIFY(oversizedLegacy.size() > 256 * 1024);
        QVERIFY(oversizedLegacy.size() < 512 * 1024);
        QVERIFY(write(path, oversizedLegacy));
        QCOMPARE(store.load().status, StoreStatus::Invalid);
        QCOMPARE(read(path), oversizedLegacy);

        auto oversizedNormalized = QJsonDocument(QJsonObject{{QStringLiteral("version"), 6},
            {QStringLiteral("accounts"), QJsonArray{}}, {QStringLiteral("grants"), QJsonArray{}},
            {QStringLiteral("serviceConnections"), QJsonArray{}},
            {QStringLiteral("consumerBindings"), QJsonArray{}},
            {QStringLiteral("cleanupRecords"), QJsonArray{}}}).toJson(QJsonDocument::Compact);
        oversizedNormalized.insert(oversizedNormalized.size() - 1, QByteArray(512 * 1024, ' '));
        QVERIFY(oversizedNormalized.size() > 512 * 1024);
        QVERIFY(write(path, oversizedNormalized));
        QCOMPARE(store.load().status, StoreStatus::Invalid);
        QCOMPARE(read(path), oversizedNormalized);

        QVERIFY(QFile::remove(path));
        auto oversizedOutput = calendarOnly();
        auto &connection = oversizedOutput.serviceConnections[0];
        connection.calendars.clear();
        for (int index = 0; index < 256; ++index) {
            connection.calendars.append({connection.calendarHomeUrl + QString::number(index) + u'/'
                    + QString(2200, u'a'),
                QStringLiteral("Calendar")});
        }
        QVERIFY(validAccountSnapshot(oversizedOutput));
        QCOMPARE(store.save(oversizedOutput), StoreStatus::Invalid);
        QVERIFY(!QFile::exists(path));
    }

    void v5MaximumLiveAndOrphanOwnersMigrateLosslessly() {
        QTemporaryDir directory;
        const AccountStore store(directory.filePath(QStringLiteral("accounts.json")));
        QJsonArray accounts;
        for (int index = 0; index < 32; ++index) {
            const QString server = QStringLiteral("https://cloud-%1.example.test").arg(index);
            const QString principal = server + QStringLiteral("/principals/person/");
            auto account = legacyNextcloud(uuid(), uuid(), legacyCalendar(server, principal, uuid()));
            account[QStringLiteral("server")] = server;
            account[QStringLiteral("identity")] = QStringLiteral("person-%1").arg(index);
            accounts.append(account);
        }
        QJsonArray sources;
        for (int index = 0; index < 256; ++index) {
            const QString server = QStringLiteral("https://orphan-%1.example.test").arg(index);
            sources.append(legacySource(uuid(), uuid(), QStringLiteral("caldav"), server,
                server + QStringLiteral("/principals/person/"), uuid(), true, false));
        }
        const auto bytes = QJsonDocument(QJsonObject{{QStringLiteral("version"), 5},
            {QStringLiteral("accounts"), accounts}, {QStringLiteral("pendingCleanup"), QJsonArray{}},
            {QStringLiteral("calendarSources"), sources}}).toJson(QJsonDocument::Compact);
        QVERIFY(bytes.size() <= 256 * 1024);
        QVERIFY(write(store.path(), bytes));

        const auto migrated = store.load();
        QCOMPARE(migrated.status, StoreStatus::Ready);
        QCOMPARE(read(store.path()), bytes);
        QCOMPARE(migrated.snapshot.accounts.size(), 32);
        QCOMPARE(migrated.snapshot.consumerBindings.size(), 288);
        qsizetype sourceCount = 0;
        for (const auto &binding : migrated.snapshot.consumerBindings) sourceCount += binding.sources.size();
        QCOMPARE(sourceCount, 256);
        QCOMPARE(store.save(migrated.snapshot), StoreStatus::Ready);
        QCOMPARE(store.load().snapshot, migrated.snapshot);
    }

    void v5EveryProviderTopologyMapsToTheExactGrantType() {
        struct Fixture {
            QJsonObject account;
            QString authType;
            bool calendar = false;
            bool separateCalendarGrant = false;
        };
        QList<Fixture> fixtures;
        auto identityAccount = [&](const QString &provider, const QString &server, const QString &identity,
                                   const QString &clientId, const QJsonArray &scopes, bool emailVerified,
                                   const QString &authType) {
            auto account = legacyNextcloud(uuid(), uuid());
            account[QStringLiteral("providerId")] = provider;
            account[QStringLiteral("server")] = server;
            account[QStringLiteral("identity")] = identity;
            account[QStringLiteral("clientId")] = clientId;
            account[QStringLiteral("grantedScopes")] = scopes;
            account[QStringLiteral("emailVerified")] = emailVerified;
            fixtures.append({account, authType, false, false});
        };
        identityAccount(QStringLiteral("nextcloud"), QStringLiteral("https://cloud.example.test/nextcloud"),
            QStringLiteral("person"), {}, {}, false, QStringLiteral("nextcloud-login"));
        identityAccount(QStringLiteral("google"), QStringLiteral("https://accounts.google.com"),
            QStringLiteral("subject-one"), QStringLiteral("synthetic-client.apps.googleusercontent.com"),
            {QStringLiteral("openid"), QStringLiteral("email")}, true, QStringLiteral("google-oauth"));
        identityAccount(QStringLiteral("microsoft"),
            QStringLiteral("https://login.microsoftonline.com/9188040d-6c67-4c5b-b112-36a304b66dad/v2.0"),
            QStringLiteral("pairwise-subject"), QStringLiteral("11111111-2222-3333-4444-555555555555"),
            {QStringLiteral("openid"), QStringLiteral("profile"), QStringLiteral("email")}, false,
            QStringLiteral("microsoft-oauth"));
        identityAccount(QStringLiteral("fastmail"), QStringLiteral("https://api.fastmail.com"),
            QStringLiteral("u-personal_123"), QStringLiteral("synthetic-fastmail-client"),
            {QStringLiteral("urn:ietf:params:jmap:core")}, false, QStringLiteral("fastmail-oauth"));

        auto calendarAccount = [&](const QString &provider, const QString &server) {
            const QString accountId = uuid();
            const QString generation = uuid();
            const QString principal = server + QStringLiteral("/principals/person/");
            auto account = legacyNextcloud(accountId, generation,
                legacyCalendar(server, principal, generation));
            account[QStringLiteral("providerId")] = provider;
            account[QStringLiteral("server")] = server;
            account[QStringLiteral("identity")] = principal;
            fixtures.append({account, QStringLiteral("caldav-password"), true, false});
        };
        calendarAccount(QStringLiteral("icloud"), QStringLiteral("https://caldav.icloud.com"));
        calendarAccount(QStringLiteral("yahoo"), QStringLiteral("https://caldav.calendar.yahoo.com"));
        calendarAccount(QStringLiteral("fastmail"), QStringLiteral("https://caldav.fastmail.com"));
        calendarAccount(QStringLiteral("caldav"), QStringLiteral("https://dav.example.test"));

        auto attachedFastmail = legacyNextcloud(uuid(), uuid());
        attachedFastmail[QStringLiteral("providerId")] = QStringLiteral("fastmail");
        attachedFastmail[QStringLiteral("server")] = QStringLiteral("https://api.fastmail.com");
        attachedFastmail[QStringLiteral("identity")] = QStringLiteral("u-personal_456");
        attachedFastmail[QStringLiteral("clientId")] = QStringLiteral("synthetic-fastmail-client");
        attachedFastmail[QStringLiteral("grantedScopes")] = QJsonArray{
            QStringLiteral("urn:ietf:params:jmap:core")};
        attachedFastmail[QStringLiteral("calendar")] = legacyCalendar(
            QStringLiteral("https://caldav.fastmail.com"),
            QStringLiteral("https://caldav.fastmail.com/principals/person/"), uuid());
        fixtures.append({attachedFastmail, QStringLiteral("fastmail-oauth"), true, true});

        for (const auto &fixture : fixtures) {
            QTemporaryDir directory;
            const AccountStore store(directory.filePath(QStringLiteral("accounts.json")));
            const auto bytes = QJsonDocument(QJsonObject{{QStringLiteral("version"), 5},
                {QStringLiteral("accounts"), QJsonArray{fixture.account}},
                {QStringLiteral("pendingCleanup"), QJsonArray{}},
                {QStringLiteral("calendarSources"), QJsonArray{}}}).toJson(QJsonDocument::Compact);
            QVERIFY(write(store.path(), bytes));
            const auto loaded = store.load();
            QCOMPARE(loaded.status, StoreStatus::Ready);
            QCOMPARE(read(store.path()), bytes);
            QCOMPARE(loaded.snapshot.accounts.size(), 1);
            QCOMPARE(findGrant(loaded.snapshot, loaded.snapshot.accounts[0].primaryGrantId)->authType,
                     fixture.authType);
            QCOMPARE(loaded.snapshot.serviceConnections.size(), fixture.calendar ? 1 : 0);
            QCOMPARE(loaded.snapshot.grants.size(), fixture.separateCalendarGrant ? 2 : 1);
            if (fixture.calendar) {
                const auto *connection = findCalendarConnection(loaded.snapshot, loaded.snapshot.accounts[0].id);
                QVERIFY(connection);
                QCOMPARE(connection->grantIds[0] == loaded.snapshot.accounts[0].primaryGrantId,
                         !fixture.separateCalendarGrant);
            }
        }
    }

    void calendarTopologiesAndEnabledEmptyBindingRoundTrip() {
        auto attached = nextcloud();
        attachCalendar(attached, true, false);
        QVERIFY(validAccountSnapshot(attached));
        QVERIFY(findCalendarBinding(attached, attached.accounts[0].id)->enabled);

        auto only = calendarOnly(QStringLiteral("icloud"), QStringLiteral("https://caldav.icloud.com"));
        QVERIFY(validAccountSnapshot(only));
        QCOMPARE(only.serviceConnections[0].grantIds[0], only.accounts[0].primaryGrantId);

        auto invalid = attached;
        invalid.serviceConnections[0].grantIds[0] = invalid.accounts[0].primaryGrantId;
        QVERIFY(!validAccountSnapshot(invalid));
        invalid = only;
        invalid.serviceConnections[0].grantIds[0] = uuid();
        QVERIFY(!validAccountSnapshot(invalid));
        invalid = attached;
        invalid.consumerBindings.clear();
        QVERIFY(!validAccountSnapshot(invalid));

        QTemporaryDir directory;
        const AccountStore store(directory.filePath(QStringLiteral("accounts.json")));
        QCOMPARE(store.save(attached), StoreStatus::Ready);
        QCOMPARE(store.load().snapshot, attached);
    }

    void sourceAuthorizationAndRetainedOfflineIdentityAreExact() {
        auto snapshot = calendarOnly();
        auto &binding = snapshot.consumerBindings[0];
        const auto &connection = snapshot.serviceConnections[0];
        const auto &grant = snapshot.grants[0];
        binding.enabled = true;
        binding.sources.append({uuid(), snapshot.accounts[0].id, snapshot.accounts[0].providerId,
            snapshot.accounts[0].displayName, QStringLiteral("Work"), connection.calendars[0].url,
            QStringLiteral("person"), connection.principalUrl, grant.credential.generation,
            QStringLiteral("active:") + uuid(), false, true});
        QVERIFY(validAccountSnapshot(snapshot));
        QVERIFY(calendarBindingAuthorized(snapshot, binding.sources[0]));
        auto wrong = binding.sources[0];
        wrong.credentialGeneration = uuid();
        QVERIFY(!calendarBindingAuthorized(snapshot, wrong));
        wrong = binding.sources[0];
        wrong.url += QStringLiteral("other/");
        QVERIFY(!calendarBindingAuthorized(snapshot, wrong));

        const QString sourceUid = binding.sources[0].sourceUid;
        binding.enabled = false;
        binding.serviceConnectionId.clear();
        binding.sources[0].retained = true;
        binding.sources[0].syncState = QStringLiteral("paused:") + uuid();
        snapshot.accounts.clear();
        snapshot.grants.clear();
        snapshot.serviceConnections.clear();
        QVERIFY(validAccountSnapshot(snapshot));
        QCOMPARE(snapshot.consumerBindings[0].sources[0].sourceUid, sourceUid);
        QVERIFY(!calendarBindingAuthorized(snapshot, snapshot.consumerBindings[0].sources[0]));
        snapshot.consumerBindings[0].sources[0].syncState = QStringLiteral("active:") + uuid();
        QVERIFY(!validAccountSnapshot(snapshot));
    }

    void lookupsAndResolvedProjectionAreMutableAndExact() {
        auto snapshot = nextcloud();
        attachCalendar(snapshot, false, true);
        const QString accountId = snapshot.accounts[0].id;
        QVERIFY(findAccount(snapshot, accountId));
        QVERIFY(findGrant(snapshot, snapshot.accounts[0].primaryGrantId));
        QVERIFY(findServiceConnection(snapshot, snapshot.serviceConnections[0].id));
        QVERIFY(findCalendarConnection(snapshot, accountId));
        QVERIFY(findConsumerBinding(snapshot, snapshot.consumerBindings[0].id));
        QVERIFY(findCalendarBinding(snapshot, accountId));
        findAccount(snapshot, accountId)->displayName = QStringLiteral("Renamed");
        findCalendarBinding(snapshot, accountId)->enabled = false;
        const auto resolved = resolveAccount(snapshot, accountId);
        QVERIFY(resolved);
        QCOMPARE(resolved->displayName, QStringLiteral("Renamed"));
        QCOMPARE(resolved->clientId, QString());
        QVERIFY(resolved->calendar);
        QCOMPARE(resolved->calendarSources.size(), 1);
        QVERIFY(!resolved->calendarSharing);
        const AccountSnapshot &constant = snapshot;
        QVERIFY(findAccount(constant, accountId));
        QVERIFY(findGrant(constant, constant.accounts[0].primaryGrantId));
        QVERIFY(findCalendarConnection(constant, accountId));
        QVERIFY(findCalendarBinding(constant, accountId));
    }

    void malformedVersionSixCannotOverwritePriorSnapshot() {
        QTemporaryDir directory;
        const AccountStore store(directory.filePath(QStringLiteral("accounts.json")));
        const auto good = nextcloud();
        QCOMPARE(store.save(good), StoreStatus::Ready);
        const auto goodBytes = read(store.path());
        auto bad = good;
        bad.accounts[0].id.clear();
        QCOMPARE(store.save(bad), StoreStatus::Invalid);
        QCOMPARE(read(store.path()), goodBytes);
        auto object = QJsonDocument::fromJson(goodBytes).object();
        object[QStringLiteral("cleanupRecords")] = QStringLiteral("wrong");
        const auto malformed = QJsonDocument(object).toJson(QJsonDocument::Compact);
        QVERIFY(write(store.path(), malformed));
        QCOMPARE(store.load().status, StoreStatus::Invalid);
        QCOMPARE(store.save(good), StoreStatus::Invalid);
        QCOMPARE(read(store.path()), malformed);
    }
};

QTEST_GUILESS_MAIN(AccountStoreTest)
#include "account_store_test.moc"
