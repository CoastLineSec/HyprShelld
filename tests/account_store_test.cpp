#include "accountsd/account_store.h"
#include "accountsd/drive_accounts.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QScopedValueRollback>
#include <QTemporaryDir>
#include <QTest>
#include <QUuid>
#include <cerrno>
#include <limits>
#include <sys/stat.h>
#include <unistd.h>

using namespace HyprShelld::Accounts;

namespace {
thread_local mode_t failSyncType = 0;
}

extern "C" int __real_fsync(int fd);
extern "C" int __wrap_fsync(int fd) {
    struct stat state {};
    if (failSyncType && ::fstat(fd, &state) == 0 && (state.st_mode & S_IFMT) == failSyncType) {
        failSyncType = 0;
        errno = EIO;
        return -1;
    }
    return __real_fsync(fd);
}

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
    static AccountSnapshot fastmail(const QString &identity = QStringLiteral("u-personal_123")) {
        auto result = nextcloud(identity);
        result.accounts[0].providerId = QStringLiteral("fastmail");
        result.accounts[0].server = QStringLiteral("https://api.fastmail.com");
        result.grants[0].authType = QStringLiteral("fastmail-oauth");
        result.grants[0].clientId = QStringLiteral("synthetic-fastmail-client");
        result.grants[0].grantedScopes = {QStringLiteral("urn:ietf:params:jmap:core")};
        return result;
    }
    static AccountSnapshot registered(const QString &provider) {
        if (provider == QStringLiteral("fastmail")) return fastmail();
        auto result = nextcloud(QStringLiteral("subject-123"));
        auto &account = result.accounts[0];
        auto &grant = result.grants[0];
        account.providerId = provider;
        if (provider == QStringLiteral("google")) {
            account.server = QStringLiteral("https://accounts.google.com");
            grant.authType = QStringLiteral("google-oauth");
            grant.clientId = QStringLiteral("synthetic.apps.googleusercontent.com");
            grant.grantedScopes = {QStringLiteral("openid"), QStringLiteral("email")};
        } else if (provider == QStringLiteral("microsoft")) {
            account.server = QStringLiteral("https://login.microsoftonline.com/9188040d-6c67-4c5b-b112-36a304b66dad/v2.0");
            grant.authType = QStringLiteral("microsoft-oauth");
            grant.clientId = uuid();
            grant.grantedScopes = {QStringLiteral("openid"), QStringLiteral("profile"), QStringLiteral("email")};
        } else if (provider == QStringLiteral("dropbox")) {
            account.server = QStringLiteral("https://api.dropboxapi.com");
            account.identity = QStringLiteral("dbid:sample-123");
            grant.authType = QStringLiteral("dropbox-oauth");
            grant.clientId = QStringLiteral("syntheticDropboxAppKey");
            grant.grantedScopes = {QStringLiteral("account_info.read"), QStringLiteral("files.metadata.read"),
                QStringLiteral("files.content.read"), QStringLiteral("files.content.write")};
            grant.audiences = {QStringLiteral("https://api.dropboxapi.com")};
            grant.roles = {QStringLiteral("files")};
        }
        return result;
    }
    static void attachRegistered(AccountSnapshot &snapshot, const QString &kind) {
        auto &account = snapshot.accounts[0];
        AuthorizationGrant grant;
        if (account.providerId == QStringLiteral("dropbox")) grant = snapshot.grants[0];
        else {
            grant.id = uuid();
            grant.accountId = account.id;
            grant.credential = {account.id, uuid()};
            grant.clientId = snapshot.grants[0].clientId;
            grant.roles = {kind};
            if (account.providerId == QStringLiteral("google")) {
                grant.authType = QStringLiteral("google-service-oauth");
                grant.audiences = {QStringLiteral("https://www.googleapis.com")};
                grant.grantedScopes = {QStringLiteral("openid"), QStringLiteral("email"),
                    kind == QStringLiteral("calendar") ? QStringLiteral("https://www.googleapis.com/auth/calendar")
                    : kind == QStringLiteral("email") ? QStringLiteral("https://www.googleapis.com/auth/gmail.modify")
                    : QStringLiteral("https://www.googleapis.com/auth/drive")};
            } else if (account.providerId == QStringLiteral("microsoft")) {
                grant.authType = QStringLiteral("microsoft-service-oauth");
                grant.audiences = {QStringLiteral("https://graph.microsoft.com")};
                grant.grantedScopes = {QStringLiteral("openid"), QStringLiteral("profile"), QStringLiteral("email")};
                if (kind == QStringLiteral("calendar")) grant.grantedScopes.append(QStringLiteral("Calendars.ReadWrite"));
                else if (kind == QStringLiteral("email")) grant.grantedScopes.append({QStringLiteral("Mail.ReadWrite"), QStringLiteral("Mail.Send")});
                else grant.grantedScopes.append(QStringLiteral("Files.ReadWrite"));
            } else {
                grant.authType = QStringLiteral("fastmail-service-oauth");
                grant.audiences = {QStringLiteral("https://api.fastmail.com")};
                grant.grantedScopes = {QStringLiteral("urn:ietf:params:jmap:core"),
                    QStringLiteral("urn:ietf:params:jmap:mail"), QStringLiteral("urn:ietf:params:jmap:submission")};
            }
            snapshot.grants.append(grant);
        }
        ServiceConnection connection;
        connection.id = uuid();
        connection.accountId = account.id;
        connection.kind = kind;
        connection.grantIds = {grant.id};
        connection.lastCheckedUtc = checked();
        if (account.providerId == QStringLiteral("google")) connection.adapter = kind == QStringLiteral("calendar")
            ? QStringLiteral("google-calendar-api") : kind == QStringLiteral("email")
            ? QStringLiteral("gmail-api") : QStringLiteral("google-drive-api");
        else if (account.providerId == QStringLiteral("microsoft")) connection.adapter = QStringLiteral("microsoft-graph-")
            + (kind == QStringLiteral("email") ? QStringLiteral("mail") : kind);
        else if (account.providerId == QStringLiteral("fastmail")) connection.adapter = QStringLiteral("fastmail-jmap-mail");
        else connection.adapter = QStringLiteral("dropbox-files-api");
        RegisteredServiceDetails details;
        details.resourceId = QStringLiteral("resource-123");
        details.displayName = QStringLiteral("Synthetic resource");
        details.authorizedOperations = kind == QStringLiteral("email")
            ? QStringList{QStringLiteral("read"), QStringLiteral("send"), QStringLiteral("write")}
            : QStringList{QStringLiteral("read"), QStringLiteral("write")};
        if (kind == QStringLiteral("files")) details.quotaAvailable = std::numeric_limits<quint64>::max();
        connection.registered = details;
        snapshot.serviceConnections.append(connection);
    }
    static void attachCalendar(AccountSnapshot &snapshot, bool enabled = false, bool source = false) {
        auto &account = snapshot.accounts[0];
        const QString grantId = uuid();
        const QString connectionId = uuid();
        const QString server = account.providerId == QStringLiteral("fastmail")
            ? QStringLiteral("https://caldav.fastmail.com") : account.server;
        const QString principal = server + QStringLiteral("/principals/") + account.id + u'/';
        const QString calendarHome = server + QStringLiteral("/calendars/") + account.id + u'/';
        const QString calendarUrl = calendarHome + QStringLiteral("work/");
        snapshot.grants.append({grantId, account.id, QStringLiteral("caldav-password"),
            {account.id, uuid()}, {}, {}, false});
        ServiceConnection connection;
        connection.id = connectionId;
        connection.accountId = account.id;
        connection.kind = QStringLiteral("calendar");
        connection.adapter = QStringLiteral("caldav");
        connection.grantIds = {grantId};
        connection.lastCheckedUtc = checked();
        connection.calendar = CalendarServiceDetails{server, principal,
            calendarHome, {{calendarUrl, QStringLiteral("Work")}}};
        snapshot.serviceConnections.append(connection);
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
        ServiceConnection connection;
        connection.id = connectionId;
        connection.accountId = accountId;
        connection.kind = QStringLiteral("calendar");
        connection.adapter = QStringLiteral("caldav");
        connection.grantIds = {grantId};
        connection.lastCheckedUtc = checked();
        connection.calendar = CalendarServiceDetails{server, principal,
            server + QStringLiteral("/calendars/person/"), {{calendarUrl, QStringLiteral("Work")}}};
        result.serviceConnections.append(connection);
        result.consumerBindings.append({uuid(), accountId, connectionId,
            QStringLiteral("eds-calendar"), false, {}});
        return result;
    }
    static StoredMailEndpoint incoming(const QString &login = QStringLiteral("person@example.test")) {
        return {QStringLiteral("imap"), QStringLiteral("imap.example.test"), 993,
                QStringLiteral("tls"), QStringLiteral("PLAIN"), login};
    }
    static StoredMailEndpoint outgoing(const QString &login = QStringLiteral("person@example.test")) {
        return {QStringLiteral("smtp"), QStringLiteral("smtp.example.test"), 587,
                QStringLiteral("starttls"), QStringLiteral("LOGIN"), login};
    }
    static void attachEmail(AccountSnapshot &snapshot, bool sharedCredential = false) {
        auto &account = snapshot.accounts[0];
        auto in = incoming(account.identity);
        auto out = outgoing(account.identity);
        if (account.providerId == QStringLiteral("icloud")) {
            in.host = QStringLiteral("imap.mail.me.com");
            out.host = QStringLiteral("smtp.mail.me.com");
        } else if (account.providerId == QStringLiteral("yahoo")) {
            in.host = QStringLiteral("imap.mail.yahoo.com");
            out.host = QStringLiteral("smtp.mail.yahoo.com");
            out.port = 465;
            out.transport = QStringLiteral("tls");
        } else if (account.providerId == QStringLiteral("fastmail")) {
            in.host = QStringLiteral("imap.fastmail.com");
            out.host = QStringLiteral("smtp.fastmail.com");
            out.port = 465;
            out.transport = QStringLiteral("tls");
        } else if (account.providerId == QStringLiteral("mailbox")) {
            in.host = QStringLiteral("imap.mailbox.org");
            out.host = QStringLiteral("smtp.mailbox.org");
            out.port = 465;
            out.transport = QStringLiteral("tls");
        }
        const QString incomingGrantId = uuid();
        const QString outgoingGrantId = sharedCredential ? incomingGrantId : uuid();
        AuthorizationGrant incomingGrant{incomingGrantId, account.id, QStringLiteral("mail-password"),
            {account.id, uuid()}, {}, {}, false};
        incomingGrant.roles = sharedCredential
            ? QStringList{QStringLiteral("incoming"), QStringLiteral("outgoing")}
            : QStringList{QStringLiteral("incoming")};
        incomingGrant.audiences = sharedCredential
            ? QStringList{canonicalMailAuthority(in), canonicalMailAuthority(out)}
            : QStringList{canonicalMailAuthority(in)};
        snapshot.grants.append(incomingGrant);
        if (!sharedCredential) {
            AuthorizationGrant outgoingGrant{outgoingGrantId, account.id, QStringLiteral("mail-password"),
                {account.id, uuid()}, {}, {}, false};
            outgoingGrant.roles = {QStringLiteral("outgoing")};
            outgoingGrant.audiences = {canonicalMailAuthority(out)};
            snapshot.grants.append(outgoingGrant);
        }
        ServiceConnection connection;
        connection.id = uuid();
        connection.accountId = account.id;
        connection.kind = QStringLiteral("email");
        connection.adapter = QStringLiteral("imap-smtp");
        connection.grantIds = sharedCredential
            ? QStringList{incomingGrantId} : QStringList{incomingGrantId, outgoingGrantId};
        connection.lastCheckedUtc = checked();
        connection.email = EmailServiceDetails{in, out};
        snapshot.serviceConnections.append(connection);
    }
    static void attachEmailConsumer(AccountSnapshot &snapshot,
                                    const QString &state = QStringLiteral("active"),
                                    bool background = true) {
        const auto *connection = findEmailConnection(snapshot, snapshot.accounts[0].id);
        QVERIFY(connection);
        EmailConsumerBinding binding;
        binding.profileId = uuid();
        binding.accountId = snapshot.accounts[0].id;
        binding.serviceConnectionId = connection->id;
        binding.adapterKind = connection->adapter;
        for (const auto &grantId : connection->grantIds) {
            const auto *grant = findGrant(snapshot, grantId);
            QVERIFY(grant);
            binding.credentialGenerations.append(grant->credential.generation);
        }
        binding.bindingReceipt = uuid();
        binding.generation = 7;
        binding.activationState = state;
        binding.backgroundEnabled = background;
        snapshot.emailConsumerBindings.append(binding);
    }
    static void attachFiles(AccountSnapshot &snapshot) {
        auto &account = snapshot.accounts[0];
        QString server = QStringLiteral("https://files.example.test/dav/");
        if (account.providerId == QStringLiteral("fastmail"))
            server = QStringLiteral("https://myfiles.fastmail.com/");
        else if (account.providerId == QStringLiteral("mailbox"))
            server = QStringLiteral("https://dav.mailbox.org/servlet/webdav.infostore/Userstore/");
        const QString grantId = uuid();
        AuthorizationGrant grant{grantId, account.id, QStringLiteral("webdav-password"),
            {account.id, uuid()}, {}, {}, false};
        grant.audiences = {server};
        grant.roles = {QStringLiteral("files")};
        snapshot.grants.append(grant);
        ServiceConnection connection;
        connection.id = uuid();
        connection.accountId = account.id;
        connection.kind = QStringLiteral("files");
        connection.adapter = QStringLiteral("webdav");
        connection.grantIds = {grantId};
        connection.lastCheckedUtc = checked();
        connection.files = FilesServiceDetails{{server, account.identity}, QStringLiteral("Files"),
            {QStringLiteral("1"), QStringLiteral("quota")},
            {QStringLiteral("GET"), QStringLiteral("OPTIONS"), QStringLiteral("PROPFIND")},
            quint64(4096), quint64(1024)};
        snapshot.serviceConnections.append(connection);
    }
    static CompanionServiceDetails companion(const QString &id, const QString &version,
                                             const QString &resourceId = {}) {
        return {id, version, QString::number(::getuid()),
            id == QStringLiteral("proton-mail-bridge")
                ? QStringLiteral("default") : QStringLiteral("auth-session"),
            QStringLiteral("external-companion"), resourceId,
            id == QStringLiteral("proton-mail-bridge")
                ? QStringLiteral("Proton Mail Bridge") : QStringLiteral("Proton Drive")};
    }
    static AccountSnapshot protonMailBridge() {
        AccountSnapshot result;
        const QString accountId = uuid();
        const QString grantId = uuid();
        const QString login = QStringLiteral("bridge-user");
        const QString fingerprint(64, u'a');
        StoredMailEndpoint in{QStringLiteral("imap"), QStringLiteral("127.0.0.1"), 1143,
            QStringLiteral("starttls"), QStringLiteral("PLAIN"), login, fingerprint};
        StoredMailEndpoint out{QStringLiteral("smtp"), QStringLiteral("127.0.0.1"), 1025,
            QStringLiteral("starttls"), QStringLiteral("PLAIN"), login, fingerprint};
        result.accounts.append({accountId, QStringLiteral("proton"), {}, login,
            QStringLiteral("Proton Mail"), grantId, checked(), false, false});
        AuthorizationGrant grant{grantId, accountId, QStringLiteral("mail-password"),
            {accountId, uuid()}, {}, {}, false};
        grant.roles = {QStringLiteral("incoming"), QStringLiteral("outgoing")};
        grant.audiences = {canonicalMailAuthority(in), canonicalMailAuthority(out)};
        result.grants.append(grant);
        ServiceConnection connection;
        connection.id = uuid();
        connection.accountId = accountId;
        connection.kind = QStringLiteral("email");
        connection.adapter = QStringLiteral("proton-mail-bridge");
        connection.grantIds = {grantId};
        connection.lastCheckedUtc = checked();
        connection.email = EmailServiceDetails{in, out};
        connection.companion = companion(connection.adapter, QStringLiteral("3.27.0"), login);
        result.serviceConnections.append(connection);
        return result;
    }
    static AccountSnapshot protonDriveCli() {
        AccountSnapshot result;
        const QString accountId = uuid();
        const QString opaqueResource = QString(22, u'A') + u'~' + QString(22, u'b');
        result.accounts.append({accountId, QStringLiteral("proton"), {}, opaqueResource,
            QStringLiteral("Proton Drive"), {}, checked(), false, false});
        ServiceConnection connection;
        connection.id = uuid();
        connection.accountId = accountId;
        connection.kind = QStringLiteral("files");
        connection.adapter = QStringLiteral("proton-drive-cli");
        connection.lastCheckedUtc = checked();
        connection.companion = companion(connection.adapter, QStringLiteral("0.8.0"), opaqueResource);
        result.serviceConnections.append(connection);
        return result;
    }
    static AccountSnapshot experimentalICloudDrive(bool retainPrimaryPassword = false) {
        auto result = calendarOnly(QStringLiteral("icloud"),
                                   QStringLiteral("https://caldav.icloud.com"));
        const auto &account = result.accounts[0];
        const QString grantId = uuid();
        AuthorizationGrant grant{grantId, account.id,
            QStringLiteral("icloud-drive-session"), {account.id, uuid()}, {}, {}, false};
        grant.roles = {QStringLiteral("files")};
        result.grants.append(grant);
        ServiceConnection connection;
        connection.id = uuid();
        connection.accountId = account.id;
        connection.kind = QStringLiteral("files");
        connection.adapter = QStringLiteral("rclone-icloud-drive");
        connection.grantIds = {grantId};
        connection.lastCheckedUtc = checked();
        connection.experimental = ExperimentalServiceDetails{
            QStringLiteral("1.75.1"), QString(64, u'a'),
            QStringLiteral("iCloud Drive"), QStringLiteral("hyprshelld-secret-service"),
            QStringLiteral("apple-account-verified"), retainPrimaryPassword
                ? QStringLiteral("primary-password-retained") : QStringLiteral("session-only"),
            {QStringLiteral("drive-service-validation")},
            retainPrimaryPassword ? std::optional<QString>{uuid()} : std::nullopt};
        result.serviceConnections.append(connection);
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
    void validationOnlyDrivesNeverPublishContentAccess()
    {
        for (const auto &snapshot : {protonDriveCli(), experimentalICloudDrive(false), experimentalICloudDrive(true)}) {
            QTemporaryDir temporary;
            QVERIFY(temporary.isValid());
            AccountStore store(temporary.filePath("accounts.json"));
            QCOMPARE(store.save(snapshot), StoreStatus::Ready);
            const auto accountId = snapshot.accounts.first().id;
            const auto *drive = findFilesConnection(snapshot, accountId);
            QVERIFY(drive);
            // Even a record left by a different build must not turn
            // companion metadata or a validation session into file access.
            const auto generation = uuid();
            const QJsonObject record{{"generation", generation}, {"visible", true}, {"binding", QString(64, 'a')}};
            QCOMPARE(store.saveDriveGrants(QJsonDocument(QJsonObject{{"version", 1},
                {"drives", QJsonObject{{drive->id, record}}}}).toJson(QJsonDocument::Compact)), StoreStatus::Ready);
            DriveGrants grants(store.path());
            QCOMPARE(grants.status(snapshot), "{}");
            QCOMPARE(grants.list(snapshot), "[]");
            QVERIFY(!grants.setVisible(snapshot, accountId, generation, true));
            for (const auto action : {"list", "download", "upload", "delete"})
                QVERIFY(!grants.permits(snapshot, drive->id, generation, action));
            QCOMPARE(store.load().snapshot, snapshot);
        }
    }
    void missingReadDoesNotCreateAnything() {
        QTemporaryDir directory;
        const auto path = directory.filePath(QStringLiteral("new/accounts/accounts.json"));
        const AccountStore store(path);
        QCOMPARE(store.load().status, StoreStatus::Ready);
        QVERIFY(store.load().snapshot.accounts.isEmpty());
        QVERIFY(!QFile::exists(directory.filePath(QStringLiteral("new"))));
    }

    void roundTripVersionElevenIsPrivateAtomicAndSecretFree() {
        QTemporaryDir directory;
        const auto path = directory.filePath(QStringLiteral("accounts/accounts.json"));
        const AccountStore store(path);
        auto snapshot = nextcloud();
        snapshot.cleanupRecords.append({QStringLiteral("vault-credential"),
            {snapshot.accounts[0].id, uuid()}});
        QCOMPARE(store.save(snapshot), StoreStatus::Ready);
        QCOMPARE(AccountStore(path).load().snapshot, snapshot);
        const auto root = QJsonDocument::fromJson(read(path)).object();
        QCOMPARE(root.value(QStringLiteral("version")).toInt(), 11);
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
        QVERIFY(!bytes.contains("\"password\""));
        QVERIFY(!bytes.contains("passwordBase64"));
        QVERIFY(!bytes.contains("accessToken"));
        QVERIFY(!bytes.contains("refreshToken"));
    }

    void fileSyncFailurePreservesPreviousRegistry() {
        QTemporaryDir directory;
        const auto path = directory.filePath(QStringLiteral("accounts/accounts.json"));
        const AccountStore store(path);
        const auto original = nextcloud();
        QCOMPARE(store.save(original), StoreStatus::Ready);
        const auto bytes = read(path);
        auto updated = original;
        updated.grants[0].credential.generation = uuid();
        {
            QScopedValueRollback<mode_t> inject(failSyncType, S_IFREG);
            QCOMPARE(store.save(updated), StoreStatus::IoError);
            QCOMPARE(failSyncType, mode_t(0));
        }
        QCOMPARE(read(path), bytes);
        QCOMPARE(AccountStore(path).load().snapshot, original);
        QCOMPARE(store.save(updated), StoreStatus::Ready);
        QCOMPARE(AccountStore(path).load().snapshot, updated);
    }

    void directorySyncFailureReportsUncertainCommit() {
        QTemporaryDir directory;
        const auto path = directory.filePath(QStringLiteral("accounts/accounts.json"));
        const AccountStore store(path);
        auto snapshot = nextcloud();
        QCOMPARE(store.save(snapshot), StoreStatus::Ready);
        snapshot.accounts[0].removalPending = true;
        {
            QScopedValueRollback<mode_t> inject(failSyncType, S_IFDIR);
            QCOMPARE(store.save(snapshot), StoreStatus::DurabilityUnknown);
            QCOMPARE(failSyncType, mode_t(0));
        }
        QCOMPARE(AccountStore(path).load().snapshot, snapshot);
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
        QTest::newRow("future") << QByteArray(R"({"version":12,"futureRecords":[]})")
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
            QCOMPARE(QJsonDocument::fromJson(read(store.path())).object()[QStringLiteral("version")].toInt(), 11);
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
        QCOMPARE(QJsonDocument::fromJson(read(store.path())).object()[QStringLiteral("version")].toInt(), 11);
        QCOMPARE(store.load().snapshot, first.snapshot);
    }

    void v6CalendarGraphLoadsLosslesslyAndUpgradesOnlyOnSave() {
        QTemporaryDir directory;
        const AccountStore store(directory.filePath(QStringLiteral("accounts.json")));
        auto expected = nextcloud();
        attachCalendar(expected, true, true);
        expected.cleanupRecords.append({QStringLiteral("vault-credential"),
            {expected.accounts[0].id, uuid()}});
        QCOMPARE(store.save(expected), StoreStatus::Ready);

        auto root = QJsonDocument::fromJson(read(store.path())).object();
        root[QStringLiteral("version")] = 6;
        root.remove(QStringLiteral("emailConsumerBindings"));
        QJsonArray grants;
        for (const auto &value : root.value(QStringLiteral("grants")).toArray()) {
            auto grant = value.toObject();
            grant.remove(QStringLiteral("audiences"));
            grant.remove(QStringLiteral("roles"));
            grants.append(grant);
        }
        root[QStringLiteral("grants")] = grants;
        QJsonArray connections;
        for (const auto &value : root.value(QStringLiteral("serviceConnections")).toArray()) {
            auto connection = value.toObject();
            const auto details = connection.take(QStringLiteral("details")).toObject();
            for (auto it = details.begin(); it != details.end(); ++it)
                connection.insert(it.key(), it.value());
            connections.append(connection);
        }
        root[QStringLiteral("serviceConnections")] = connections;
        const auto versionSix = QJsonDocument(root).toJson(QJsonDocument::Compact);
        QVERIFY(write(store.path(), versionSix));

        const auto loaded = store.load();
        QCOMPARE(loaded.status, StoreStatus::Ready);
        QCOMPARE(loaded.snapshot, expected);
        QCOMPARE(read(store.path()), versionSix);
        QCOMPARE(store.save(loaded.snapshot), StoreStatus::Ready);
        QCOMPARE(QJsonDocument::fromJson(read(store.path())).object()
            .value(QStringLiteral("version")).toInt(), 11);
        QCOMPARE(store.load().snapshot, expected);

        QJsonArray excessiveCleanup;
        for (int index = 0; index < 129; ++index) {
            excessiveCleanup.append(QJsonObject{{QStringLiteral("kind"), QStringLiteral("vault-credential")},
                {QStringLiteral("credential"), QJsonObject{
                    {QStringLiteral("accountId"), expected.accounts[0].id},
                    {QStringLiteral("generation"), uuid()}}}});
        }
        root[QStringLiteral("cleanupRecords")] = excessiveCleanup;
        const auto oldEnvelopeOverflow = QJsonDocument(root).toJson(QJsonDocument::Compact);
        QVERIFY(oldEnvelopeOverflow.size() <= 512 * 1024);
        QVERIFY(write(store.path(), oldEnvelopeOverflow));
        QCOMPARE(store.load().status, StoreStatus::Invalid);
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
        QVERIFY(normalizedBytes.size() <= 2 * 1024 * 1024);
        QCOMPARE(QJsonDocument::fromJson(normalizedBytes).object()[QStringLiteral("version")].toInt(), 11);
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

        auto oversizedVersionSeven = QJsonDocument(QJsonObject{{QStringLiteral("version"), 7},
            {QStringLiteral("accounts"), QJsonArray{}}, {QStringLiteral("grants"), QJsonArray{}},
            {QStringLiteral("serviceConnections"), QJsonArray{}},
            {QStringLiteral("consumerBindings"), QJsonArray{}},
            {QStringLiteral("cleanupRecords"), QJsonArray{}}}).toJson(QJsonDocument::Compact);
        oversizedVersionSeven.insert(oversizedVersionSeven.size() - 1,
                                     QByteArray(2 * 1024 * 1024, ' '));
        QVERIFY(oversizedVersionSeven.size() > 2 * 1024 * 1024);
        QVERIFY(write(path, oversizedVersionSeven));
        QCOMPARE(store.load().status, StoreStatus::Invalid);
        QCOMPARE(read(path), oversizedVersionSeven);

        QVERIFY(QFile::remove(path));
        AccountSnapshot oversizedOutput;
        for (int accountIndex = 0; accountIndex < 4; ++accountIndex) {
            auto part = calendarOnly(QStringLiteral("caldav"),
                QStringLiteral("https://dav-%1.example.test").arg(accountIndex));
            auto &connection = *part.serviceConnections[0].calendar;
            connection.calendars.clear();
            for (int index = 0; index < 256; ++index) {
                connection.calendars.append({connection.calendarHomeUrl + QString::number(index) + u'/'
                        + QString(2200, u'a'), QStringLiteral("Calendar")});
            }
            oversizedOutput.accounts.append(part.accounts);
            oversizedOutput.grants.append(part.grants);
            oversizedOutput.serviceConnections.append(part.serviceConnections);
            oversizedOutput.consumerBindings.append(part.consumerBindings);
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

    void calendarEmailAndFilesCoexistUnboundAndRoundTripLosslessly() {
        auto snapshot = fastmail();
        attachCalendar(snapshot, false, false);
        attachEmail(snapshot, false);
        attachFiles(snapshot);
        auto *files = findFilesConnection(snapshot, snapshot.accounts[0].id);
        QVERIFY(files && files->files);
        files->files->quotaAvailable = std::numeric_limits<quint64>::max();
        files->files->quotaUsed = quint64(0);
        QVERIFY(validAccountSnapshot(snapshot));
        QCOMPARE(snapshot.grants.size(), 5);
        QCOMPARE(snapshot.serviceConnections.size(), 3);
        QCOMPARE(snapshot.consumerBindings.size(), 1);
        QCOMPARE(snapshot.consumerBindings[0].serviceConnectionId,
                 findCalendarConnection(snapshot, snapshot.accounts[0].id)->id);

        const auto resolved = resolveAccount(snapshot, snapshot.accounts[0].id);
        QVERIFY(resolved && resolved->calendar && resolved->email && resolved->files);
        QCOMPARE(resolved->email->incoming.endpoint.authentication, QStringLiteral("PLAIN"));
        QCOMPARE(resolved->email->outgoing.endpoint.authentication, QStringLiteral("LOGIN"));
        QCOMPARE(resolved->files->details.quotaAvailable,
                 std::optional<quint64>(std::numeric_limits<quint64>::max()));
        QCOMPARE(resolved->files->details.methods,
                 QStringList({QStringLiteral("GET"), QStringLiteral("OPTIONS"),
                              QStringLiteral("PROPFIND")}));

        QTemporaryDir directory;
        const AccountStore store(directory.filePath(QStringLiteral("accounts.json")));
        QCOMPARE(store.save(snapshot), StoreStatus::Ready);
        QCOMPARE(store.load().snapshot, snapshot);
        const auto bytes = read(store.path());
        QVERIFY(bytes.contains("18446744073709551615"));
        QVERIFY(!bytes.contains("app-password-sentinel"));
        QVERIFY(!bytes.contains("refreshToken"));
    }

    void emailConsumerBindingIsVersionedRotatableAndSecretFree() {
        auto snapshot = fastmail();
        attachEmail(snapshot, false);
        attachEmailConsumer(snapshot);
        QVERIFY(validAccountSnapshot(snapshot));
        const auto resolved = resolveAccount(snapshot, snapshot.accounts[0].id);
        QVERIFY(resolved && resolved->emailConsumer);
        QCOMPARE(resolved->emailConsumer->activationState, QStringLiteral("active"));
        QCOMPARE(resolved->emailConsumer->generation, quint64(7));

        QTemporaryDir directory;
        const AccountStore store(directory.filePath(QStringLiteral("accounts.json")));
        QCOMPARE(store.save(snapshot), StoreStatus::Ready);
        const auto bytes = read(store.path());
        QVERIFY(bytes.contains("emailConsumerBindings"));
        QVERIFY(!bytes.contains("accessToken"));
        QVERIFY(!bytes.contains("refreshToken"));
        QCOMPARE(store.load().snapshot, snapshot);

        auto retained = snapshot;
        retained.emailConsumerBindings[0].activationState = QStringLiteral("off-retained");
        retained.emailConsumerBindings[0].backgroundEnabled = false;
        QVERIFY(validAccountSnapshot(retained));
        QCOMPARE(store.save(retained), StoreStatus::Ready);
        QCOMPARE(store.load().snapshot, retained);

        auto invalid = snapshot;
        invalid.emailConsumerBindings[0].credentialGenerations[0] = uuid();
        QVERIFY(!validAccountSnapshot(invalid));
        invalid = snapshot;
        invalid.emailConsumerBindings[0].adapterKind = QStringLiteral("gmail-api");
        QVERIFY(!validAccountSnapshot(invalid));
        invalid = snapshot;
        invalid.emailConsumerBindings[0].activationState = QStringLiteral("paused");
        QVERIFY(!validAccountSnapshot(invalid));
        invalid.emailConsumerBindings[0].backgroundEnabled = false;
        QVERIFY(validAccountSnapshot(invalid));

        auto root = QJsonDocument::fromJson(bytes).object();
        auto bindings = root.value(QStringLiteral("emailConsumerBindings")).toArray();
        auto binding = bindings[0].toObject();
        binding.insert(QStringLiteral("password"), QStringLiteral("SECRET_SENTINEL"));
        bindings[0] = binding;
        root[QStringLiteral("emailConsumerBindings")] = bindings;
        QVERIFY(write(store.path(), QJsonDocument(root).toJson(QJsonDocument::Compact)));
        QCOMPARE(store.load().status, StoreStatus::Invalid);
    }

    void versionTenEmailConnectionMigratesToEmaildOffWithoutRewrite() {
        auto snapshot = fastmail();
        attachEmail(snapshot, false);
        QTemporaryDir directory;
        const AccountStore store(directory.filePath(QStringLiteral("accounts.json")));
        QCOMPARE(store.save(snapshot), StoreStatus::Ready);
        auto root = QJsonDocument::fromJson(read(store.path())).object();
        root[QStringLiteral("version")] = 10;
        root.remove(QStringLiteral("emailConsumerBindings"));
        const auto versionTen = QJsonDocument(root).toJson(QJsonDocument::Compact);
        QVERIFY(write(store.path(), versionTen));
        const auto loaded = store.load();
        QCOMPARE(loaded.status, StoreStatus::Ready);
        QVERIFY(loaded.snapshot.emailConsumerBindings.isEmpty());
        QCOMPARE(loaded.snapshot, snapshot);
        QCOMPARE(read(store.path()), versionTen);
        QCOMPARE(store.save(loaded.snapshot), StoreStatus::Ready);
        const auto upgraded = QJsonDocument::fromJson(read(store.path())).object();
        QCOMPARE(upgraded.value(QStringLiteral("version")).toInt(), 11);
        QVERIFY(upgraded.value(QStringLiteral("emailConsumerBindings")).toArray().isEmpty());
    }

    void serviceOnlyAccountsAndNextcloudCredentialReuseAreStrict() {
        AccountSnapshot mailOnly;
        mailOnly.accounts.append({uuid(), QStringLiteral("custom"), {},
            QStringLiteral("mail-user@example.test"), QStringLiteral("Mail"), uuid(),
            checked(), false, false});
        attachEmail(mailOnly, true);
        mailOnly.accounts[0].primaryGrantId = mailOnly.grants[0].id;
        QVERIFY(validAccountSnapshot(mailOnly));
        QVERIFY(resolveAccount(mailOnly, mailOnly.accounts[0].id)->email);

        AccountSnapshot filesOnly;
        filesOnly.accounts.append({uuid(), QStringLiteral("webdav"), {},
            QStringLiteral("files-user@example.test"), QStringLiteral("Files"), uuid(),
            checked(), false, false});
        attachFiles(filesOnly);
        filesOnly.accounts[0].primaryGrantId = filesOnly.grants[0].id;
        QVERIFY(validAccountSnapshot(filesOnly));
        QVERIFY(resolveAccount(filesOnly, filesOnly.accounts[0].id)->files);

        auto combined = mailOnly;
        attachFiles(combined);
        const QString filesGrantId = combined.serviceConnections.last().grantIds.first();
        combined.accounts[0].primaryGrantId = filesGrantId;
        QVERIFY(validAccountSnapshot(combined));
        auto missingPromotion = combined;
        missingPromotion.grants.removeIf([&](const AuthorizationGrant &grant) {
            return grant.id == filesGrantId;
        });
        missingPromotion.serviceConnections.removeLast();
        QVERIFY(!validAccountSnapshot(missingPromotion));
        combined.serviceConnections.removeIf([](const ServiceConnection &connection) {
            return connection.kind == QStringLiteral("email");
        });
        combined.grants.removeIf([](const AuthorizationGrant &grant) {
            return grant.authType == QStringLiteral("mail-password");
        });
        QVERIFY(validAccountSnapshot(combined));

        auto nextcloudSnapshot = nextcloud();
        ServiceConnection filesConnection;
        filesConnection.id = uuid();
        filesConnection.accountId = nextcloudSnapshot.accounts[0].id;
        filesConnection.kind = QStringLiteral("files");
        filesConnection.adapter = QStringLiteral("webdav");
        filesConnection.grantIds = {nextcloudSnapshot.accounts[0].primaryGrantId};
        filesConnection.lastCheckedUtc = checked();
        filesConnection.files = FilesServiceDetails{{
            QStringLiteral("https://cloud.example.test/nextcloud/remote.php/dav/files/person/"),
            QStringLiteral("person")}, QStringLiteral("Cloud files"),
            {QStringLiteral("1"), QStringLiteral("quota")},
            {QStringLiteral("GET"), QStringLiteral("OPTIONS"), QStringLiteral("PROPFIND")},
            quint64(8192), quint64(1024)};
        nextcloudSnapshot.serviceConnections.append(filesConnection);
        attachEmail(nextcloudSnapshot, false);
        QVERIFY(validAccountSnapshot(nextcloudSnapshot));
        QCOMPARE(nextcloudSnapshot.grants[0].authType, QStringLiteral("nextcloud-login"));
        QCOMPARE(findFilesConnection(nextcloudSnapshot, nextcloudSnapshot.accounts[0].id)
                     ->grantIds.first(), nextcloudSnapshot.accounts[0].primaryGrantId);

        auto wrongRoot = nextcloudSnapshot;
        findFilesConnection(wrongRoot, wrongRoot.accounts[0].id)->files->endpoint.server =
            QStringLiteral("https://cloud.example.test/remote.php/dav/files/person/");
        QVERIFY(!validAccountSnapshot(wrongRoot));
        auto forbiddenServicePrimary = filesOnly;
        forbiddenServicePrimary.accounts[0].providerId = QStringLiteral("nextcloud");
        QVERIFY(!validAccountSnapshot(forbiddenServicePrimary));
    }

    void endpointAuthoritiesAndGrantScopesFailClosed() {
        StoredMailEndpoint ipv6{QStringLiteral("imap"), QStringLiteral("2001:db8::1"), 993,
            QStringLiteral("tls"), QStringLiteral("PLAIN"), QStringLiteral("user:name")};
        QCOMPARE(canonicalMailAuthority(ipv6), QStringLiteral("imaps://[2001:db8::1]:993"));
        QVERIFY(validStoredMailEndpoint(ipv6, QStringLiteral("incoming")));
        auto badEndpoint = ipv6;
        badEndpoint.host = QStringLiteral("MAIL.EXAMPLE.TEST");
        QVERIFY(canonicalMailAuthority(badEndpoint).isEmpty());
        badEndpoint = ipv6;
        badEndpoint.authentication = QStringLiteral("plain");
        QVERIFY(!validStoredMailEndpoint(badEndpoint, QStringLiteral("incoming")));

        auto snapshot = fastmail();
        attachCalendar(snapshot);
        attachEmail(snapshot, true);
        attachFiles(snapshot);
        QVERIFY(validAccountSnapshot(snapshot));
        const QString accountId = snapshot.accounts[0].id;
        const QString emailId = findEmailConnection(snapshot, accountId)->id;

        auto invalid = snapshot;
        findEmailConnection(invalid, accountId)->email->incoming.host = QStringLiteral("imap.other.test");
        QVERIFY(!validAccountSnapshot(invalid));
        invalid = snapshot;
        auto *sharedGrant = findGrant(invalid, findEmailConnection(invalid, accountId)->grantIds.first());
        sharedGrant->roles = {QStringLiteral("outgoing"), QStringLiteral("incoming")};
        QVERIFY(!validAccountSnapshot(invalid));
        invalid = snapshot;
        sharedGrant = findGrant(invalid, findEmailConnection(invalid, accountId)->grantIds.first());
        sharedGrant->audiences[0] = QStringLiteral("imap://imap.fastmail.com:993");
        QVERIFY(!validAccountSnapshot(invalid));
        invalid = snapshot;
        findFilesConnection(invalid, accountId)->files->methods = {
            QStringLiteral("PROPFIND"), QStringLiteral("GET")};
        QVERIFY(!validAccountSnapshot(invalid));
        invalid = snapshot;
        findFilesConnection(invalid, accountId)->files->methods = {QStringLiteral("EXECUTE")};
        QVERIFY(!validAccountSnapshot(invalid));
        invalid = snapshot;
        auto duplicate = *findEmailConnection(invalid, accountId);
        duplicate.id = uuid();
        invalid.serviceConnections.append(duplicate);
        QVERIFY(!validAccountSnapshot(invalid));
        invalid = snapshot;
        invalid.consumerBindings[0].serviceConnectionId = emailId;
        QVERIFY(!validAccountSnapshot(invalid));
    }

    void maximumThirtyTwoAccountsCarryAllThreeServicesAndFiveGrants() {
        AccountSnapshot maximum;
        for (int index = 0; index < 32; ++index) {
            auto part = fastmail(QStringLiteral("u-personal_%1").arg(index));
            attachCalendar(part);
            attachEmail(part, false);
            attachFiles(part);
            maximum.accounts.append(part.accounts);
            maximum.grants.append(part.grants);
            maximum.serviceConnections.append(part.serviceConnections);
            maximum.consumerBindings.append(part.consumerBindings);
        }
        QCOMPARE(maximum.accounts.size(), 32);
        QCOMPARE(maximum.grants.size(), 160);
        QCOMPARE(maximum.serviceConnections.size(), 96);
        QCOMPARE(maximum.consumerBindings.size(), 32);
        QVERIFY(validAccountSnapshot(maximum));

        QTemporaryDir directory;
        const AccountStore store(directory.filePath(QStringLiteral("accounts.json")));
        QCOMPARE(store.save(maximum), StoreStatus::Ready);
        QVERIFY(read(store.path()).size() <= 2 * 1024 * 1024);
        QCOMPARE(store.load().snapshot, maximum);

        auto tooMany = maximum;
        tooMany.accounts.append(maximum.accounts.first());
        QVERIFY(!validAccountSnapshot(tooMany));
        tooMany = maximum;
        auto extraGrant = maximum.grants.first();
        extraGrant.id = uuid();
        extraGrant.credential.generation = uuid();
        tooMany.grants.append(extraGrant);
        QVERIFY(!validAccountSnapshot(tooMany));
    }

    void sourceAuthorizationAndRetainedOfflineIdentityAreExact() {
        auto snapshot = calendarOnly();
        auto &binding = snapshot.consumerBindings[0];
        const auto &connection = *snapshot.serviceConnections[0].calendar;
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
        auto snapshot = fastmail();
        attachCalendar(snapshot, false, true);
        attachEmail(snapshot, false);
        attachFiles(snapshot);
        const QString accountId = snapshot.accounts[0].id;
        QVERIFY(findAccount(snapshot, accountId));
        QVERIFY(findGrant(snapshot, snapshot.accounts[0].primaryGrantId));
        QVERIFY(findServiceConnection(snapshot, snapshot.serviceConnections[0].id));
        QVERIFY(findCalendarConnection(snapshot, accountId));
        QVERIFY(findEmailConnection(snapshot, accountId));
        QVERIFY(findFilesConnection(snapshot, accountId));
        QVERIFY(findConsumerBinding(snapshot, snapshot.consumerBindings[0].id));
        QVERIFY(findCalendarBinding(snapshot, accountId));
        findAccount(snapshot, accountId)->displayName = QStringLiteral("Renamed");
        findCalendarBinding(snapshot, accountId)->enabled = false;
        const auto resolved = resolveAccount(snapshot, accountId);
        QVERIFY(resolved);
        QCOMPARE(resolved->displayName, QStringLiteral("Renamed"));
        QCOMPARE(resolved->clientId, QStringLiteral("synthetic-fastmail-client"));
        QVERIFY(resolved->calendar);
        QVERIFY(resolved->email);
        QVERIFY(resolved->files);
        QCOMPARE(resolved->email->incoming.credentialGeneration,
                 findGrant(snapshot, findEmailConnection(snapshot, accountId)->grantIds.first())
                     ->credential.generation);
        QCOMPARE(resolved->files->credentialGeneration,
                 findGrant(snapshot, findFilesConnection(snapshot, accountId)->grantIds.first())
                     ->credential.generation);
        QCOMPARE(resolved->calendarSources.size(), 1);
        QVERIFY(!resolved->calendarSharing);
        const AccountSnapshot &constant = snapshot;
        QVERIFY(findAccount(constant, accountId));
        QVERIFY(findGrant(constant, constant.accounts[0].primaryGrantId));
        QVERIFY(findCalendarConnection(constant, accountId));
        QVERIFY(findEmailConnection(constant, accountId));
        QVERIFY(findFilesConnection(constant, accountId));
        QVERIFY(findCalendarBinding(constant, accountId));
    }

    void registeredServiceRoundTrip_data() {
        QTest::addColumn<QString>("provider");
        QTest::addColumn<QString>("kind");
        for (const auto &provider : {"google", "microsoft"})
            for (const auto &kind : {"calendar", "email", "files"})
                QTest::newRow(qPrintable(QString::fromLatin1(provider) + u'-' + QString::fromLatin1(kind)))
                    << QString::fromLatin1(provider) << QString::fromLatin1(kind);
        QTest::newRow("fastmail-email") << QStringLiteral("fastmail") << QStringLiteral("email");
        QTest::newRow("dropbox-files") << QStringLiteral("dropbox") << QStringLiteral("files");
    }

    void registeredServiceRoundTrip() {
        QFETCH(QString, provider);
        QFETCH(QString, kind);
        auto snapshot = registered(provider);
        attachRegistered(snapshot, kind);
        QVERIFY(validAccountSnapshot(snapshot));
        const auto resolved = resolveAccount(snapshot, snapshot.accounts[0].id);
        QVERIFY(resolved);
        const auto details = kind == QStringLiteral("calendar") ? resolved->registeredCalendar
            : kind == QStringLiteral("email") ? resolved->registeredEmail : resolved->registeredFiles;
        QVERIFY(details);
        QCOMPARE(details->resourceId, QStringLiteral("resource-123"));
        QVERIFY(!resolved->calendar && !resolved->email && !resolved->files);
        QTemporaryDir directory;
        const AccountStore store(directory.filePath(QStringLiteral("accounts.json")));
        QCOMPARE(store.save(snapshot), StoreStatus::Ready);
        QCOMPARE(store.load().snapshot, snapshot);
        const auto bytes = read(store.path());
        QCOMPARE(QJsonDocument::fromJson(bytes).object().value(QStringLiteral("version")).toInt(), 11);
        QVERIFY(!bytes.contains("accessToken"));
        QVERIFY(!bytes.contains("refreshToken"));
        if (kind == QStringLiteral("files")) QVERIFY(bytes.contains("18446744073709551615"));
    }

    void microsoftMailProfilePermissionIsLimitedToTheEmailGrant() {
        auto snapshot = registered(QStringLiteral("microsoft"));
        attachRegistered(snapshot, QStringLiteral("email"));
        QVERIFY(validAccountSnapshot(snapshot));
        auto &mail = snapshot.grants[1].grantedScopes;
        QVERIFY(!mail.contains(QStringLiteral("User.Read")));
        mail.append(QStringLiteral("User.Read"));
        QVERIFY(validAccountSnapshot(snapshot));
        QTemporaryDir directory;
        const AccountStore store(directory.filePath(QStringLiteral("accounts.json")));
        QCOMPARE(store.save(snapshot), StoreStatus::Ready);
        QCOMPARE(store.load().snapshot, snapshot);
        mail.last() = QStringLiteral("User.Read.All");
        QVERIFY(!validAccountSnapshot(snapshot));
        mail.last() = QStringLiteral("User.Read");
        snapshot.grants[0].grantedScopes.append(QStringLiteral("User.Read"));
        QVERIFY(!validAccountSnapshot(snapshot));
    }

    void registeredServiceGraphRejectsBroadenedOrMismatchedAuthority() {
        auto google = registered(QStringLiteral("google"));
        attachRegistered(google, QStringLiteral("calendar"));
        QVERIFY(validAccountSnapshot(google));
        auto invalid = google;
        invalid.grants[1].grantedScopes.append(QStringLiteral("drive"));
        QVERIFY(!validAccountSnapshot(invalid));
        invalid = google;
        invalid.grants[1].grantedScopes.last() = QStringLiteral("calendar");
        QVERIFY(!validAccountSnapshot(invalid));
        invalid = google;
        invalid.grants[1].audiences = {QStringLiteral("https://evil.example.test")};
        QVERIFY(!validAccountSnapshot(invalid));
        invalid = google;
        invalid.grants[1].roles = {QStringLiteral("calendar"), QStringLiteral("files")};
        QVERIFY(!validAccountSnapshot(invalid));
        invalid = google;
        invalid.grants[1].clientId = QStringLiteral("different.apps.googleusercontent.com");
        QVERIFY(!validAccountSnapshot(invalid));
        invalid = google;
        invalid.serviceConnections[0].adapter = QStringLiteral("google-drive-api");
        QVERIFY(!validAccountSnapshot(invalid));
        invalid = google;
        invalid.serviceConnections[0].registered->authorizedOperations = {QStringLiteral("read")};
        QVERIFY(!validAccountSnapshot(invalid));
        invalid = google;
        invalid.serviceConnections[0].registered->quotaUsed = quint64(1);
        QVERIFY(!validAccountSnapshot(invalid));
        invalid = google;
        invalid.serviceConnections[0].registered->resourceId = QStringLiteral("https://example.test/secret?token=sentinel");
        QVERIFY(!validAccountSnapshot(invalid));

        auto microsoft = registered(QStringLiteral("microsoft"));
        attachRegistered(microsoft, QStringLiteral("files"));
        QVERIFY(validAccountSnapshot(microsoft));
        invalid = microsoft;
        invalid.grants[1].grantedScopes.last() = QStringLiteral("Files.ReadWrite.All");
        QVERIFY(!validAccountSnapshot(invalid));

        auto dropbox = registered(QStringLiteral("dropbox"));
        attachRegistered(dropbox, QStringLiteral("files"));
        QVERIFY(validAccountSnapshot(dropbox));
        invalid = dropbox;
        invalid.accounts[0].primaryGrantId = uuid();
        QVERIFY(!validAccountSnapshot(invalid));
        invalid = dropbox;
        invalid.serviceConnections[0].kind = QStringLiteral("email");
        QVERIFY(!validAccountSnapshot(invalid));

        auto fastmailSnapshot = registered(QStringLiteral("fastmail"));
        attachRegistered(fastmailSnapshot, QStringLiteral("email"));
        QVERIFY(validAccountSnapshot(fastmailSnapshot));
        invalid = fastmailSnapshot;
        invalid.grants[1].renewalPending = true;
        QVERIFY(validAccountSnapshot(invalid));
        invalid.serviceConnections[0].adapter = QStringLiteral("fastmail-jmap-calendar");
        QVERIFY(!validAccountSnapshot(invalid));
    }

    void versionSevenLoadsWithoutRewriteAndUpgradesToEleven() {
        auto snapshot = nextcloud();
        attachCalendar(snapshot, false, true);
        const auto sourceUid = snapshot.consumerBindings[0].sources[0].sourceUid;
        QTemporaryDir directory;
        const AccountStore store(directory.filePath(QStringLiteral("accounts.json")));
        QCOMPARE(store.save(snapshot), StoreStatus::Ready);
        auto root = QJsonDocument::fromJson(read(store.path())).object();
        root[QStringLiteral("version")] = 7;
        root.remove(QStringLiteral("emailConsumerBindings"));
        const auto oldBytes = QJsonDocument(root).toJson(QJsonDocument::Compact);
        QVERIFY(write(store.path(), oldBytes));
        const auto loaded = store.load();
        QCOMPARE(loaded.status, StoreStatus::Ready);
        QCOMPARE(loaded.snapshot, snapshot);
        QCOMPARE(read(store.path()), oldBytes);
        QCOMPARE(loaded.snapshot.consumerBindings[0].sources[0].sourceUid, sourceUid);
        QCOMPARE(store.save(loaded.snapshot), StoreStatus::Ready);
        QCOMPARE(QJsonDocument::fromJson(read(store.path())).object().value(QStringLiteral("version")).toInt(), 11);

        auto registeredSnapshot = registered(QStringLiteral("google"));
        attachRegistered(registeredSnapshot, QStringLiteral("calendar"));
        QCOMPARE(store.save(registeredSnapshot), StoreStatus::Ready);
        root = QJsonDocument::fromJson(read(store.path())).object();
        root[QStringLiteral("version")] = 7;
        root.remove(QStringLiteral("emailConsumerBindings"));
        QVERIFY(write(store.path(), QJsonDocument(root).toJson(QJsonDocument::Compact)));
        QCOMPARE(store.load().status, StoreStatus::Invalid);
    }

    void registeredDetailsRejectUnknownAndLossyFields() {
        QTemporaryDir directory;
        const AccountStore store(directory.filePath(QStringLiteral("accounts.json")));
        auto snapshot = registered(QStringLiteral("dropbox"));
        attachRegistered(snapshot, QStringLiteral("files"));
        QCOMPARE(store.save(snapshot), StoreStatus::Ready);
        const auto good = QJsonDocument::fromJson(read(store.path())).object();
        auto malformed = good;
        auto connections = malformed.value(QStringLiteral("serviceConnections")).toArray();
        auto connection = connections[0].toObject();
        auto details = connection.value(QStringLiteral("details")).toObject();
        details.insert(QStringLiteral("accessToken"), QStringLiteral("secret-sentinel"));
        connection[QStringLiteral("details")] = details;
        connections[0] = connection;
        malformed[QStringLiteral("serviceConnections")] = connections;
        QVERIFY(write(store.path(), QJsonDocument(malformed).toJson(QJsonDocument::Compact)));
        QCOMPARE(store.load().status, StoreStatus::Invalid);

        malformed = good;
        connections = malformed.value(QStringLiteral("serviceConnections")).toArray();
        connection = connections[0].toObject();
        details = connection.value(QStringLiteral("details")).toObject();
        details[QStringLiteral("quotaAvailable")] = 9007199254740992.0;
        connection[QStringLiteral("details")] = details;
        connections[0] = connection;
        malformed[QStringLiteral("serviceConnections")] = connections;
        QVERIFY(write(store.path(), QJsonDocument(malformed).toJson(QJsonDocument::Compact)));
        QCOMPARE(store.load().status, StoreStatus::Invalid);

        malformed = good;
        connections = malformed.value(QStringLiteral("serviceConnections")).toArray();
        connection = connections[0].toObject();
        connection[QStringLiteral("adapter")] = QStringLiteral("unknown-api");
        connections[0] = connection;
        malformed[QStringLiteral("serviceConnections")] = connections;
        QVERIFY(write(store.path(), QJsonDocument(malformed).toJson(QJsonDocument::Compact)));
        QCOMPARE(store.load().status, StoreStatus::Invalid);
    }

    void versionTenCompanionsRoundTripAndResolveWithoutCloudCredentials() {
        for (const auto &snapshot : {protonMailBridge(), protonDriveCli()}) {
            QVERIFY(validAccountSnapshot(snapshot));
            const auto resolved = resolveAccount(snapshot, snapshot.accounts[0].id);
            QVERIFY(resolved);
            QTemporaryDir directory;
            const AccountStore store(directory.filePath(QStringLiteral("accounts.json")));
            QCOMPARE(store.save(snapshot), StoreStatus::Ready);
            QCOMPARE(store.load().status, StoreStatus::Ready);
            QCOMPARE(store.load().snapshot, snapshot);
            const auto bytes = read(store.path());
            QCOMPARE(QJsonDocument::fromJson(bytes).object().value(QStringLiteral("version")).toInt(), 11);
            QVERIFY(!bytes.contains("\"password\""));
            QVERIFY(!bytes.contains("accessToken"));
            QVERIFY(!bytes.contains("refreshToken"));
            if (snapshot.accounts[0].primaryGrantId.isEmpty()) {
                QVERIFY(resolved->companionFiles);
                QVERIFY(!resolved->files);
                QVERIFY(resolved->credentialGeneration.isEmpty());
                QVERIFY(snapshot.grants.isEmpty());
            } else {
                QVERIFY(resolved->companionEmail);
                QVERIFY(resolved->email);
                QCOMPARE(resolved->credentialGeneration, snapshot.grants[0].credential.generation);
                QCOMPARE(resolved->email->incoming.endpoint.certificateSha256, QString(64, u'a'));
            }
        }
    }

    void experimentalICloudDriveRoundTripsAsBoundedMetadataOnly() {
        const auto snapshot = experimentalICloudDrive(true);
        QVERIFY(validAccountSnapshot(snapshot));
        const auto resolved = resolveAccount(snapshot, snapshot.accounts[0].id);
        QVERIFY(resolved);
        QVERIFY(resolved->calendar);
        QVERIFY(resolved->experimentalFiles);
        QCOMPARE(resolved->experimentalFiles->details,
                 *snapshot.serviceConnections.last().experimental);
        QCOMPARE(resolved->experimentalFiles->credentialGeneration,
                 snapshot.grants.last().credential.generation);
        QVERIFY(!resolved->files);
        QVERIFY(!resolved->registeredFiles);
        QVERIFY(!resolved->companionFiles);

        QTemporaryDir directory;
        const AccountStore store(directory.filePath(QStringLiteral("accounts.json")));
        QCOMPARE(store.save(snapshot), StoreStatus::Ready);
        const auto loaded = store.load();
        QCOMPARE(loaded.status, StoreStatus::Ready);
        QCOMPARE(loaded.snapshot, snapshot);
        const auto bytes = read(store.path());
        const auto root = QJsonDocument::fromJson(bytes).object();
        QCOMPARE(root.value(QStringLiteral("version")).toInt(), 11);
        QVERIFY(bytes.contains("rclone-icloud-drive"));
        QVERIFY(bytes.contains("drive-service-validation"));
        QVERIFY(bytes.contains("retainedPasswordGeneration"));
        QVERIFY(!bytes.contains("sessionState"));
        QVERIFY(!bytes.contains("\"password\""));
        QVERIFY(!bytes.contains("passwordBase64"));
        QVERIFY(!bytes.contains("refreshToken"));
    }

    void experimentalICloudDriveGraphIsClosedAndUnambiguous() {
        const auto good = experimentalICloudDrive();
        QVERIFY(validAccountSnapshot(good));
        auto invalid = good;
        invalid.serviceConnections.last().experimental->adapterVersion = QStringLiteral("1.75.2");
        QVERIFY(!validAccountSnapshot(invalid));
        invalid = good;
        invalid.serviceConnections.last().experimental->resourceId =
            QStringLiteral("https://www.icloud.com/drive?token=secret");
        QVERIFY(!validAccountSnapshot(invalid));
        invalid = good;
        invalid.serviceConnections.last().experimental->displayName = QStringLiteral("Drive");
        QVERIFY(!validAccountSnapshot(invalid));
        invalid = good;
        invalid.serviceConnections.last().experimental->credentialOwner =
            QStringLiteral("rclone-config");
        QVERIFY(!validAccountSnapshot(invalid));
        invalid = good;
        invalid.serviceConnections.last().experimental->accountBinding =
            QStringLiteral("unverified");
        QVERIFY(!validAccountSnapshot(invalid));
        invalid = good;
        invalid.serviceConnections.last().experimental->retentionMode = QStringLiteral("forever");
        QVERIFY(!validAccountSnapshot(invalid));
        invalid = good;
        invalid.serviceConnections.last().experimental->retentionMode =
            QStringLiteral("primary-password-retained");
        QVERIFY(!validAccountSnapshot(invalid));
        invalid = experimentalICloudDrive(true);
        invalid.serviceConnections.last().experimental->retentionMode =
            QStringLiteral("session-only");
        QVERIFY(!validAccountSnapshot(invalid));
        invalid = experimentalICloudDrive(true);
        invalid.serviceConnections.last().experimental->retainedPasswordGeneration =
            invalid.grants.last().credential.generation;
        QVERIFY(!validAccountSnapshot(invalid));
        invalid = experimentalICloudDrive(true);
        invalid.cleanupRecords.append({QStringLiteral("vault-credential"),
            {invalid.accounts.first().id,
             *invalid.serviceConnections.last().experimental->retainedPasswordGeneration}});
        QVERIFY(!validAccountSnapshot(invalid));
        invalid = experimentalICloudDrive(true);
        invalid.serviceConnections.last().experimental->retainedPasswordGeneration =
            QString(36, u'A');
        QVERIFY(!validAccountSnapshot(invalid));
        invalid = good;
        invalid.serviceConnections.last().experimental->authorizedOperations =
            {QStringLiteral("read")};
        QVERIFY(!validAccountSnapshot(invalid));
        invalid = good;
        invalid.serviceConnections.last().registered = RegisteredServiceDetails{};
        QVERIFY(!validAccountSnapshot(invalid));
        invalid = good;
        invalid.grants.last().authType = QStringLiteral("webdav-password");
        QVERIFY(!validAccountSnapshot(invalid));
        invalid = good;
        invalid.grants.last().roles = {QStringLiteral("calendar")};
        QVERIFY(!validAccountSnapshot(invalid));
        invalid = good;
        invalid.grants.last().audiences = {QStringLiteral("https://www.icloud.com")};
        QVERIFY(!validAccountSnapshot(invalid));
        invalid = good;
        invalid.accounts[0].primaryGrantId = invalid.grants.last().id;
        QVERIFY(!validAccountSnapshot(invalid));
    }

    void experimentalICloudDriveJsonRejectsUnknownFieldsAndOlderVersions() {
        QTemporaryDir directory;
        const AccountStore store(directory.filePath(QStringLiteral("accounts.json")));
        QCOMPARE(store.save(experimentalICloudDrive()), StoreStatus::Ready);
        const auto good = QJsonDocument::fromJson(read(store.path())).object();
        auto malformed = good;
        auto connections = malformed.value(QStringLiteral("serviceConnections")).toArray();
        auto connection = connections.last().toObject();
        auto details = connection.value(QStringLiteral("details")).toObject();
        details[QStringLiteral("sessionState")] = QStringLiteral("secret-sentinel");
        connection[QStringLiteral("details")] = details;
        connections[connections.size() - 1] = connection;
        malformed[QStringLiteral("serviceConnections")] = connections;
        QVERIFY(write(store.path(), QJsonDocument(malformed).toJson(QJsonDocument::Compact)));
        QCOMPARE(store.load().status, StoreStatus::Invalid);

        malformed = good;
        malformed[QStringLiteral("version")] = 9;
        QVERIFY(write(store.path(), QJsonDocument(malformed).toJson(QJsonDocument::Compact)));
        QCOMPARE(store.load().status, StoreStatus::Invalid);
    }

    void versionNineRowsLoadLosslesslyAndUpgradeToEleven() {
        auto ordinaryMail = calendarOnly(QStringLiteral("icloud"),
            QStringLiteral("https://caldav.icloud.com"));
        attachEmail(ordinaryMail, false);
        QVERIFY(findEmailConnection(ordinaryMail, ordinaryMail.accounts.first().id));
        QVERIFY(findEmailConnection(ordinaryMail, ordinaryMail.accounts.first().id)
            ->email->incoming.certificateSha256.isEmpty());
        auto registeredFiles = registered(QStringLiteral("google"));
        attachRegistered(registeredFiles, QStringLiteral("files"));
        const QList<AccountSnapshot> snapshots{protonMailBridge(), protonDriveCli(),
            ordinaryMail, registeredFiles};
        for (const auto &snapshot : snapshots) {
            QTemporaryDir directory;
            const AccountStore store(directory.filePath(QStringLiteral("accounts.json")));
            QCOMPARE(store.save(snapshot), StoreStatus::Ready);
            auto root = QJsonDocument::fromJson(read(store.path())).object();
            root[QStringLiteral("version")] = 9;
            root.remove(QStringLiteral("emailConsumerBindings"));
            const auto versionNine = QJsonDocument(root).toJson(QJsonDocument::Compact);
            QVERIFY(write(store.path(), versionNine));
            const auto loaded = store.load();
            QCOMPARE(loaded.status, StoreStatus::Ready);
            QCOMPARE(loaded.snapshot, snapshot);
            QCOMPARE(read(store.path()), versionNine);
            QCOMPARE(store.save(loaded.snapshot), StoreStatus::Ready);
            const auto upgraded = QJsonDocument::fromJson(read(store.path())).object();
            QCOMPARE(upgraded.value(QStringLiteral("version")).toInt(), 11);
            QCOMPARE(store.load().snapshot, snapshot);
        }
    }

    void bridgeVersionIsMetadataWhenLoadingAccounts() {
        QTemporaryDir directory;
        const AccountStore store(directory.filePath("accounts.json"));
        auto saved = protonMailBridge();
        for (const auto *version : {"3.25.9", "3.27.3", "3.28.0", "4.0.0", "99.0.0"}) {
            saved.serviceConnections.first().companion->version = version;
            QCOMPARE(store.save(saved), StoreStatus::Ready);
            const auto loaded = store.load();
            QCOMPARE(loaded.status, StoreStatus::Ready);
            QCOMPARE(loaded.snapshot, saved);
        }
        for (const auto *version : {"", "03.27.3", "3.27", "3.27.3-rc1", "3.27.0 "}) {
            saved.serviceConnections.first().companion->version = version;
            QVERIFY(!validAccountSnapshot(saved));
        }
    }

    void companionGraphRejectsCredentialCopyAndAmbiguousAuthority() {
        auto mail = protonMailBridge();
        QVERIFY(validAccountSnapshot(mail));
        auto invalid = mail;
        invalid.serviceConnections[0].email->incoming.host = QStringLiteral("localhost");
        QVERIFY(!validAccountSnapshot(invalid));
        invalid = mail;
        invalid.serviceConnections[0].email->outgoing.certificateSha256 = QString(64, u'b');
        QVERIFY(!validAccountSnapshot(invalid));
        invalid = mail;
        invalid.serviceConnections[0].email->incoming.certificateSha256 = QString(64, u'A');
        QVERIFY(!validAccountSnapshot(invalid));
        invalid = mail;
        invalid.serviceConnections[0].companion->credentialOwner = QStringLiteral("hyprshelld");
        QVERIFY(!validAccountSnapshot(invalid));
        invalid = mail;
        invalid.serviceConnections[0].companion->resourceId = QStringLiteral("different-mailbox");
        QVERIFY(!validAccountSnapshot(invalid));
        invalid = mail;
        invalid.serviceConnections[0].companion->sessionOwnerUid.prepend(u'0');
        QVERIFY(!validAccountSnapshot(invalid));
        invalid = mail;
        invalid.serviceConnections[0].grantIds.clear();
        QVERIFY(!validAccountSnapshot(invalid));
        invalid = mail;
        invalid.serviceConnections[0].adapter = QStringLiteral("imap-smtp");
        QVERIFY(!validAccountSnapshot(invalid));

        auto drive = protonDriveCli();
        QVERIFY(validAccountSnapshot(drive));
        invalid = drive;
        invalid.accounts[0].primaryGrantId = uuid();
        QVERIFY(!validAccountSnapshot(invalid));
        invalid = drive;
        invalid.serviceConnections[0].companion->resourceId = QStringLiteral("https://drive.proton.me/?token=secret");
        QVERIFY(!validAccountSnapshot(invalid));
        invalid = drive;
        invalid.serviceConnections[0].companion->version = QStringLiteral("0.8.1");
        QVERIFY(!validAccountSnapshot(invalid));
        invalid = drive;
        invalid.serviceConnections[0].files = FilesServiceDetails{};
        QVERIFY(!validAccountSnapshot(invalid));
        invalid = drive;
        invalid.cleanupRecords.append({QStringLiteral("vault-credential"),
            {invalid.accounts[0].id, uuid()}});
        QVERIFY(!validAccountSnapshot(invalid));
        invalid = drive;
        auto duplicateAccount = drive.accounts[0];
        duplicateAccount.id = uuid();
        duplicateAccount.identity = QString(22, u'C') + u'~' + QString(22, u'd');
        auto duplicateConnection = drive.serviceConnections[0];
        duplicateConnection.id = uuid();
        duplicateConnection.accountId = duplicateAccount.id;
        duplicateConnection.companion->resourceId = duplicateAccount.identity;
        drive.accounts.append(duplicateAccount);
        drive.serviceConnections.append(duplicateConnection);
        QVERIFY(!validAccountSnapshot(drive));
    }

    void versionEightMailLoadsWithoutRewriteAndUpgradesToEleven() {
        auto snapshot = fastmail();
        attachEmail(snapshot, true);
        QTemporaryDir directory;
        const AccountStore store(directory.filePath(QStringLiteral("accounts.json")));
        QCOMPARE(store.save(snapshot), StoreStatus::Ready);
        auto root = QJsonDocument::fromJson(read(store.path())).object();
        root[QStringLiteral("version")] = 8;
        root.remove(QStringLiteral("emailConsumerBindings"));
        auto connections = root.value(QStringLiteral("serviceConnections")).toArray();
        auto connection = connections[0].toObject();
        auto details = connection.value(QStringLiteral("details")).toObject();
        for (const auto &name : {QStringLiteral("incoming"), QStringLiteral("outgoing")}) {
            auto endpoint = details.value(name).toObject();
            endpoint.remove(QStringLiteral("certificateSha256"));
            details[name] = endpoint;
        }
        connection[QStringLiteral("details")] = details;
        connections[0] = connection;
        root[QStringLiteral("serviceConnections")] = connections;
        const auto versionEight = QJsonDocument(root).toJson(QJsonDocument::Compact);
        QVERIFY(write(store.path(), versionEight));
        const auto loaded = store.load();
        QCOMPARE(loaded.status, StoreStatus::Ready);
        QCOMPARE(loaded.snapshot, snapshot);
        QCOMPARE(read(store.path()), versionEight);
        QCOMPARE(store.save(loaded.snapshot), StoreStatus::Ready);
        root = QJsonDocument::fromJson(read(store.path())).object();
        QCOMPARE(root.value(QStringLiteral("version")).toInt(), 11);
        details = root.value(QStringLiteral("serviceConnections")).toArray()[0]
            .toObject().value(QStringLiteral("details")).toObject();
        QVERIFY(details.value(QStringLiteral("incoming")).toObject()
            .contains(QStringLiteral("certificateSha256")));
    }

    void companionJsonRejectsUnknownSecretAndMissingPinFields() {
        QTemporaryDir directory;
        const AccountStore store(directory.filePath(QStringLiteral("accounts.json")));
        QCOMPARE(store.save(protonMailBridge()), StoreStatus::Ready);
        const auto goodMail = QJsonDocument::fromJson(read(store.path())).object();
        auto malformed = goodMail;
        auto connections = malformed.value(QStringLiteral("serviceConnections")).toArray();
        auto connection = connections[0].toObject();
        auto details = connection.value(QStringLiteral("details")).toObject();
        auto companionDetails = details.value(QStringLiteral("companion")).toObject();
        companionDetails[QStringLiteral("refreshToken")] = QStringLiteral("secret-sentinel");
        details[QStringLiteral("companion")] = companionDetails;
        connection[QStringLiteral("details")] = details;
        connections[0] = connection;
        malformed[QStringLiteral("serviceConnections")] = connections;
        QVERIFY(write(store.path(), QJsonDocument(malformed).toJson(QJsonDocument::Compact)));
        QCOMPARE(store.load().status, StoreStatus::Invalid);

        malformed = goodMail;
        connections = malformed.value(QStringLiteral("serviceConnections")).toArray();
        connection = connections[0].toObject();
        details = connection.value(QStringLiteral("details")).toObject();
        auto incomingDetails = details.value(QStringLiteral("incoming")).toObject();
        incomingDetails.remove(QStringLiteral("certificateSha256"));
        details[QStringLiteral("incoming")] = incomingDetails;
        connection[QStringLiteral("details")] = details;
        connections[0] = connection;
        malformed[QStringLiteral("serviceConnections")] = connections;
        QVERIFY(write(store.path(), QJsonDocument(malformed).toJson(QJsonDocument::Compact)));
        QCOMPARE(store.load().status, StoreStatus::Invalid);

        QTemporaryDir driveDirectory;
        const AccountStore driveStore(driveDirectory.filePath(QStringLiteral("accounts.json")));
        QCOMPARE(driveStore.save(protonDriveCli()), StoreStatus::Ready);
        malformed = QJsonDocument::fromJson(read(driveStore.path())).object();
        connections = malformed.value(QStringLiteral("serviceConnections")).toArray();
        connection = connections[0].toObject();
        details = connection.value(QStringLiteral("details")).toObject();
        details[QStringLiteral("credential")] = QStringLiteral("secret-sentinel");
        connection[QStringLiteral("details")] = details;
        connections[0] = connection;
        malformed[QStringLiteral("serviceConnections")] = connections;
        QVERIFY(write(driveStore.path(), QJsonDocument(malformed).toJson(QJsonDocument::Compact)));
        QCOMPARE(driveStore.load().status, StoreStatus::Invalid);
    }

    void versionSevenParserRejectsUnknownAndLossyServiceMetadata() {
        QTemporaryDir directory;
        const AccountStore store(directory.filePath(QStringLiteral("accounts.json")));
        auto snapshot = fastmail();
        attachEmail(snapshot, false);
        attachFiles(snapshot);
        QCOMPARE(store.save(snapshot), StoreStatus::Ready);
        const auto good = QJsonDocument::fromJson(read(store.path())).object();

        auto malformed = good;
        auto connections = malformed.value(QStringLiteral("serviceConnections")).toArray();
        auto email = connections[0].toObject();
        auto emailDetails = email.value(QStringLiteral("details")).toObject();
        emailDetails.insert(QStringLiteral("credential"), QStringLiteral("must-not-appear"));
        email[QStringLiteral("details")] = emailDetails;
        connections[0] = email;
        malformed[QStringLiteral("serviceConnections")] = connections;
        QVERIFY(write(store.path(), QJsonDocument(malformed).toJson(QJsonDocument::Compact)));
        QCOMPARE(store.load().status, StoreStatus::Invalid);

        malformed = good;
        connections = malformed.value(QStringLiteral("serviceConnections")).toArray();
        auto files = connections[1].toObject();
        auto filesDetails = files.value(QStringLiteral("details")).toObject();
        filesDetails[QStringLiteral("quotaAvailable")] = 4096.0;
        files[QStringLiteral("details")] = filesDetails;
        connections[1] = files;
        malformed[QStringLiteral("serviceConnections")] = connections;
        QVERIFY(write(store.path(), QJsonDocument(malformed).toJson(QJsonDocument::Compact)));
        QCOMPARE(store.load().status, StoreStatus::Invalid);

        malformed = good;
        auto grants = malformed.value(QStringLiteral("grants")).toArray();
        auto grant = grants[1].toObject();
        grant[QStringLiteral("roles")] = QStringLiteral("incoming");
        grants[1] = grant;
        malformed[QStringLiteral("grants")] = grants;
        QVERIFY(write(store.path(), QJsonDocument(malformed).toJson(QJsonDocument::Compact)));
        QCOMPARE(store.load().status, StoreStatus::Invalid);
    }

    void malformedVersionSevenCannotOverwritePriorSnapshot() {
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
