#include "accountsd/email_credential_lease_server.h"
#include "emaild/email_credential_lease_client.h"

#include <QDateTime>
#include <QElapsedTimer>
#include <QFile>
#include <QLocalServer>
#include <QLocalSocket>
#include <QTemporaryDir>
#include <QUuid>
#include "shared_runtime_fixture.h"
#include <QtTest>

#include <sys/stat.h>
#include <unistd.h>

using namespace HyprShelld;
using namespace HyprShelld::Accounts;
namespace Lease = HyprShelld::EmailCredentialLease;

namespace {

QString id()
{
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

class FakeVault final : public CredentialVault {
public:
    CredentialReference reference;
    Credential credential;
    int reads = 0;
    std::function<void()> readHook;

    VaultStatus ensureReady(bool, GCancellable *) override { return VaultStatus::Ready; }
    VaultResult read(const CredentialReference &requested, bool allowPrompt,
                     GCancellable *) override
    {
        ++reads;
        if (readHook)
            readHook();
        if (allowPrompt || requested != reference)
            return {VaultStatus::NotFound, {}};
        return {VaultStatus::Ready, credential};
    }
    VaultStatus write(const CredentialReference &, const Credential &, bool,
                      GCancellable *) override { return VaultStatus::Failed; }
    VaultStatus remove(const CredentialReference &, bool,
                       GCancellable *) override { return VaultStatus::Failed; }
    VaultStatus removeAccount(const QString &, bool,
                              GCancellable *) override { return VaultStatus::Failed; }
};

EmailCredentialPeerEvidence exactEvidence(pid_t pid = ::getpid(), uid_t uid = ::geteuid())
{
    const auto invocation = QByteArray(Lease::invocationIdSize, 'i');
    return {
        uid, pid, uid, pid,
        QStringLiteral("/usr/bin/hyprshelld-emaild"),
        QStringLiteral("/usr/bin/hyprshelld-emaild"),
        true, true, true,
        QStringLiteral("hyprshelld-emaild.service"),
        QStringLiteral("/user.slice/emaild"),
        QStringLiteral("/user.slice/emaild"),
        invocation,
    };
}

class FakeEvidenceProvider final : public EmailCredentialPeerEvidenceProvider {
public:
    int calls = 0;
    bool replaceOwnerAfterAccept = false;
    EmailCredentialPeerEvidence evidence(pid_t pid, uid_t uid) override
    {
        ++calls;
        auto result = exactEvidence(pid, uid);
        if (replaceOwnerAfterAccept && calls > 1)
            ++result.emailBusOwnerPid;
        return result;
    }
};

struct Fixture {
    AccountSnapshot snapshot;
    std::shared_ptr<FakeVault> vault = std::make_shared<FakeVault>();
    Lease::Request request;
    QByteArray secret = QByteArrayLiteral("PRIVATE_LEASE_SENTINEL");
    QByteArray pin = QByteArray(32, 'P');

    Fixture()
    {
        const auto accountId = id();
        const auto incomingGrantId = id();
        const auto outgoingGrantId = id();
        const auto connectionId = id();
        const auto profileId = id();
        const auto receipt = id();
        const auto incomingGeneration = id();
        const auto outgoingGeneration = id();
        const auto now = QDateTime::currentDateTimeUtc();
        const auto login = QStringLiteral("person@example.test");

        AccountRecord account;
        account.id = accountId;
        account.providerId = QStringLiteral("yahoo");
        account.identity = login;
        account.displayName = QStringLiteral("Person");
        account.primaryGrantId = incomingGrantId;
        account.lastCheckedUtc = now;
        snapshot.accounts.append(account);

        StoredMailEndpoint incoming{
            QStringLiteral("imap"), QStringLiteral("imap.mail.yahoo.com"), 993,
            QStringLiteral("tls"), QStringLiteral("PLAIN"), login};
        StoredMailEndpoint outgoing{
            QStringLiteral("smtp"), QStringLiteral("smtp.mail.yahoo.com"), 465,
            QStringLiteral("tls"), QStringLiteral("LOGIN"), login};
        AuthorizationGrant incomingGrant;
        incomingGrant.id = incomingGrantId;
        incomingGrant.accountId = accountId;
        incomingGrant.authType = QStringLiteral("mail-password");
        incomingGrant.credential = {accountId, incomingGeneration};
        incomingGrant.audiences = {canonicalMailAuthority(incoming)};
        incomingGrant.roles = {QStringLiteral("incoming")};
        snapshot.grants.append(incomingGrant);
        AuthorizationGrant outgoingGrant;
        outgoingGrant.id = outgoingGrantId;
        outgoingGrant.accountId = accountId;
        outgoingGrant.authType = QStringLiteral("mail-password");
        outgoingGrant.credential = {accountId, outgoingGeneration};
        outgoingGrant.audiences = {canonicalMailAuthority(outgoing)};
        outgoingGrant.roles = {QStringLiteral("outgoing")};
        snapshot.grants.append(outgoingGrant);

        ServiceConnection connection;
        connection.id = connectionId;
        connection.accountId = accountId;
        connection.kind = QStringLiteral("email");
        connection.adapter = QStringLiteral("imap-smtp");
        connection.grantIds = {incomingGrantId, outgoingGrantId};
        connection.lastCheckedUtc = now;
        connection.email = EmailServiceDetails{incoming, outgoing};
        snapshot.serviceConnections.append(connection);

        EmailConsumerBinding binding;
        binding.profileId = profileId;
        binding.accountId = accountId;
        binding.serviceConnectionId = connectionId;
        binding.adapterKind = connection.adapter;
        binding.credentialGenerations = {incomingGeneration, outgoingGeneration};
        binding.bindingReceipt = receipt;
        binding.generation = 7;
        binding.activationState = QStringLiteral("active");
        binding.backgroundEnabled = true;
        snapshot.emailConsumerBindings.append(binding);

        vault->reference = incomingGrant.credential;
        vault->credential.loginName = login;
        vault->credential.password = secret;
        vault->credential.providerId = QStringLiteral("mail-password");
        vault->credential.authorities = incomingGrant.audiences;

        request.requestId = id();
        request.profileId = profileId;
        request.role = QStringLiteral("incoming");
        request.bindingReceipt = receipt;
        request.bindingGeneration = 7;
        request.challenge = QByteArray(Lease::challengeSize, 'c');
        request.serviceInvocationId = QByteArray(Lease::invocationIdSize, 'i');
    }

    void useRole(const QString &role)
    {
        request.role = role;
        for (const auto &grant : snapshot.grants) {
            if (!grant.roles.contains(role))
                continue;
            vault->reference = grant.credential;
            vault->credential.authorities = grant.audiences;
            return;
        }
        QFAIL("fixture has no grant for requested role");
    }

    void makeFastmail()
    {
        auto &account = snapshot.accounts[0];
        account.providerId = QStringLiteral("fastmail");
        account.identity = QStringLiteral("u-alice");
        account.server = QStringLiteral("https://api.fastmail.com");
        auto &primary = snapshot.grants[0];
        primary.authType = QStringLiteral("fastmail-oauth");
        primary.clientId = QStringLiteral("synthetic-fastmail-client");
        primary.grantedScopes = {QStringLiteral("urn:ietf:params:jmap:core")};
        primary.roles.clear();
        primary.audiences.clear();
        auto &mail = snapshot.grants[1];
        mail.authType = QStringLiteral("fastmail-service-oauth");
        mail.clientId = primary.clientId;
        mail.grantedScopes = {QStringLiteral("urn:ietf:params:jmap:core"),
                              QStringLiteral("urn:ietf:params:jmap:mail"),
                              QStringLiteral("urn:ietf:params:jmap:submission")};
        mail.roles = {QStringLiteral("email")};
        mail.audiences = {account.server};
        auto &connection = snapshot.serviceConnections[0];
        connection.adapter = QStringLiteral("fastmail-jmap-mail");
        connection.grantIds = {mail.id};
        connection.email.reset();
        connection.registered = RegisteredServiceDetails{
            account.identity, account.displayName, {"read", "send", "write"}, {}, {}};
        auto &binding = snapshot.emailConsumerBindings[0];
        binding.adapterKind = connection.adapter;
        binding.credentialGenerations = {mail.credential.generation};
        request.role = QStringLiteral("api");
    }

    void makeProtonBridge()
    {
        const auto login = QStringLiteral("bridge-user");
        auto &account = snapshot.accounts[0];
        account.providerId = QStringLiteral("proton");
        account.identity = login;
        account.displayName = QStringLiteral("Proton Mail");

        auto &connection = snapshot.serviceConnections[0];
        connection.adapter = QStringLiteral("proton-mail-bridge");
        const auto fingerprint = QString::fromLatin1(pin.toHex());
        connection.email = EmailServiceDetails{
            {QStringLiteral("imap"), QStringLiteral("127.0.0.1"), 1143,
             QStringLiteral("starttls"), QStringLiteral("PLAIN"), login,
             fingerprint},
            {QStringLiteral("smtp"), QStringLiteral("127.0.0.1"), 1025,
             QStringLiteral("starttls"), QStringLiteral("PLAIN"), login,
             fingerprint}};
        connection.companion = CompanionServiceDetails{
            QStringLiteral("proton-mail-bridge"), QStringLiteral("3.27.0"),
            QString::number(::getuid()), QStringLiteral("default"),
            QStringLiteral("external-companion"), login,
            QStringLiteral("Proton Mail Bridge")};

        snapshot.grants.resize(1);
        auto &grant = snapshot.grants[0];
        grant.roles = {QStringLiteral("incoming"), QStringLiteral("outgoing")};
        grant.audiences = {
            canonicalMailAuthority(connection.email->incoming),
            canonicalMailAuthority(connection.email->outgoing)};
        connection.grantIds = {grant.id};
        snapshot.emailConsumerBindings[0].adapterKind = connection.adapter;
        snapshot.emailConsumerBindings[0].credentialGenerations = {
            grant.credential.generation};

        vault->reference = grant.credential;
        vault->credential.loginName = login;
        vault->credential.authorities = grant.audiences;
        useRole(QStringLiteral("incoming"));
    }
};

bool nextFrame(QLocalSocket &socket, QByteArray &payload)
{
    QByteArray input;
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < 3000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        input.append(socket.readAll());
        const auto state = Lease::takeFrame(input, payload);
        if (state == Lease::FrameState::Ready)
            return input.isEmpty();
        if (state == Lease::FrameState::Invalid)
            return false;
        QTest::qWait(5);
    }
    return false;
}

bool exchange(const QString &socketPath, Lease::Request request, QByteArray &payload)
{
    QLocalSocket socket;
    socket.connectToServer(socketPath);
    QElapsedTimer timer;
    timer.start();
    while (socket.state() != QLocalSocket::ConnectedState && timer.elapsed() < 3000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        QTest::qWait(5);
    }
    if (socket.state() != QLocalSocket::ConnectedState)
        return false;
    QByteArray helloPayload;
    if (!nextFrame(socket, helloPayload)
        || !Lease::decodeHello(helloPayload, request.challenge))
        return false;
    const auto frame = Lease::framed(Lease::encodeRequest(request));
    if (frame.isEmpty() || socket.write(frame) != frame.size())
        return false;
    socket.flush();
    return nextFrame(socket, payload);
}

} // namespace

class EmailCredentialLeaseTest final : public QObject {
    Q_OBJECT
private slots:
    void sharedRepairNeverFollowsLinksOrChangesOtherParents()
    {
        QTemporaryDir runtime;
        QVERIFY(runtime.isValid());
        const auto prior = qgetenv("XDG_RUNTIME_DIR");
        const auto restore = qScopeGuard([&] {
            if (prior.isNull()) qunsetenv("XDG_RUNTIME_DIR");
            else qputenv("XDG_RUNTIME_DIR", prior);
        });
        qputenv("XDG_RUNTIME_DIR", QFile::encodeName(runtime.path()));
        const auto shared = runtime.filePath("hyprshelld");
        const auto other = runtime.filePath("other");
        QVERIFY(QDir().mkdir(other));
        QCOMPARE(::chmod(QFile::encodeName(other), 0755), 0);
        QVERIFY(QFile::link(other, shared));
        const auto start = [](const QString &parent) {
            EmailCredentialLeaseServer server(parent + "/lease.sock",
                std::make_unique<FakeEvidenceProvider>(), [] { return AccountSnapshot{}; },
                std::make_shared<FakeVault>());
            return server.start();
        };
        QVERIFY(!start(shared));
        QVERIFY(!start(other));
        struct stat st {};
        QCOMPARE(::lstat(QFile::encodeName(other), &st), 0);
        QCOMPARE(st.st_mode & 07777, 0755);
        QVERIFY(QFileInfo(shared).isSymLink());
        QVERIFY(QFile::remove(shared));
        QVERIFY(QDir().rename(other, shared));
        QFile sibling(shared + "/existing");
        QVERIFY(sibling.open(QIODevice::WriteOnly));
        QVERIFY(start(shared));
        QVERIFY(sibling.exists());
        QCOMPARE(::lstat(QFile::encodeName(shared), &st), 0);
        QCOMPARE(st.st_mode & 07777, 0700);
    }

    void leaseNeverUnlinksAReplacement()
    {
        QTemporaryDir runtime;
        QVERIFY(runtime.isValid());
        const auto path = runtime.filePath("lease.sock");
        const auto makeServer = [&] {
            return std::make_unique<EmailCredentialLeaseServer>(
                path, std::make_unique<FakeEvidenceProvider>(),
                [] { return AccountSnapshot{}; }, std::make_shared<FakeVault>());
        };
        QFile obstacle(path);
        QVERIFY(obstacle.open(QIODevice::WriteOnly));
        obstacle.close();
        QVERIFY(!makeServer()->start());
        QVERIFY(obstacle.exists());
        QVERIFY(obstacle.remove());
        QVERIFY(QFile::link(runtime.filePath("missing"), path));
        QVERIFY(!makeServer()->start());
        QVERIFY(QFileInfo(path).isSymLink());
        QVERIFY(obstacle.remove());
        QVERIFY(QDir().mkdir(path));
        QVERIFY(!makeServer()->start());
        QVERIFY(QDir().rmdir(path));
        {
            auto running = makeServer();
            QVERIFY(running->start());
            QVERIFY(obstacle.remove());
            QVERIFY(obstacle.open(QIODevice::WriteOnly));
            obstacle.close();
        }
        QVERIFY(obstacle.exists());
        QVERIFY(obstacle.remove());
        QVERIFY(makeServer()->start());
        QVERIFY(!obstacle.exists());
    }

    void replacesOwnedSocketLeftByPreviousProcess()
    {
        QTemporaryDir runtime;
        QVERIFY(runtime.isValid());
        const auto path = runtime.filePath("lease.sock");
        {
            // Preserve the socket node when the listener shuts down.
            QLocalServer old;
            const auto original = runtime.filePath("old.sock");
            QVERIFY(old.listen(original));
            QCOMPARE(::rename(QFile::encodeName(original), QFile::encodeName(path)), 0);
        }
        QVERIFY(QFileInfo::exists(path));
        EmailCredentialLeaseServer server(path, std::make_unique<FakeEvidenceProvider>(),
            [] { return AccountSnapshot{}; }, std::make_shared<FakeVault>());
        QVERIFY(server.start());
        QLocalSocket client;
        client.connectToServer(path);
        QVERIFY(client.waitForConnected(1000));
        QTRY_VERIFY(client.bytesAvailable() > 0);
    }

    void failedChannelRestartsOnTheSameObject()
    {
        QTemporaryDir runtime;
        QVERIFY(runtime.isValid());
        const auto path = runtime.filePath("lease.sock");
        EmailCredentialLeaseServer server(path, std::make_unique<FakeEvidenceProvider>(),
            [] { return AccountSnapshot{}; }, std::make_shared<FakeVault>());
        QFile obstacle(path);
        QVERIFY(obstacle.open(QIODevice::WriteOnly));
        obstacle.close();
        QVERIFY(!server.start());
        QVERIFY(obstacle.remove());
        QTRY_VERIFY_WITH_TIMEOUT(QFileInfo::exists(path), 5500);
        struct stat status {};
        QCOMPARE(::lstat(QFile::encodeName(path), &status), 0);
        QCOMPARE(status.st_mode & 0777, 0600);
        QLocalSocket client;
        client.connectToServer(path);
        QVERIFY(client.waitForConnected(1000));
        QTRY_VERIFY(client.bytesAvailable() > 0);
    }

    void sharedRuntimePrivacy_data() { sharedRuntimePrivacyData(); }

    void sharedRuntimePrivacy()
    {
        checkSharedRuntimePrivacy([&](const QTemporaryDir &runtime) {
            EmailCredentialLeaseServer server(runtime.filePath("hyprshelld/lease.sock"),
                std::make_unique<FakeEvidenceProvider>(), [] { return AccountSnapshot{}; },
                std::make_shared<FakeVault>());
            QVERIFY(server.start());
        });
    }

    void peerEvidenceRejectsEveryIdentityMismatch()
    {
        const auto invocation = QByteArray(Lease::invocationIdSize, 'i');
        auto check = [&](EmailCredentialPeerEvidence evidence, const QString &code) {
            QString actual;
            QVERIFY(!validEmailCredentialPeerEvidence(evidence, invocation, &actual));
            QCOMPARE(actual, code);
        };
        QVERIFY(validEmailCredentialPeerEvidence(exactEvidence(), invocation));
        auto evidence = exactEvidence(); evidence.socketUid += 1;
        check(evidence, QStringLiteral("peer-uid-mismatch"));
        evidence = exactEvidence(); evidence.emailBusOwnerPid += 1;
        check(evidence, QStringLiteral("peer-owner-mismatch"));
        evidence = exactEvidence(); evidence.expectedExecutableOwnedByRoot = false;
        check(evidence, QStringLiteral("peer-executable-mismatch"));
        evidence = exactEvidence(); evidence.expectedExecutableImmutable = false;
        check(evidence, QStringLiteral("peer-executable-mismatch"));
        evidence = exactEvidence(); evidence.executableIdentityMatches = false;
        check(evidence, QStringLiteral("peer-executable-mismatch"));
        evidence = exactEvidence(); evidence.userUnit = QStringLiteral("other.service");
        check(evidence, QStringLiteral("peer-unit-mismatch"));
        evidence = exactEvidence(); evidence.processCgroup += QStringLiteral("/old");
        check(evidence, QStringLiteral("peer-cgroup-mismatch"));
        evidence = exactEvidence(); evidence.invocationId.fill('x');
        check(evidence, QStringLiteral("peer-generation-mismatch"));
    }

    void emaildAuthenticatesTheCurrentAccountsdGeneration()
    {
        Emaild::AccountsCredentialPeerEvidence evidence;
        evidence.socketUid = ::geteuid();
        evidence.socketPid = ::getpid();
        evidence.sessionUid = ::geteuid();
        evidence.accountsBusOwnerPid = ::getpid();
        evidence.executablePath = QStringLiteral("/usr/bin/hyprshelld-accountsd");
        evidence.expectedExecutablePath = evidence.executablePath;
        evidence.expectedExecutableOwnedByRoot = true;
        evidence.expectedExecutableImmutable = true;
        evidence.executableIdentityMatches = true;
        evidence.userUnit = QStringLiteral("hyprshelld-accountsd.service");
        evidence.processCgroup = QStringLiteral("/user.slice/accountsd");
        evidence.unitControlGroup = evidence.processCgroup;
        evidence.invocationId = QByteArray(Lease::invocationIdSize, 'a');
        QVERIFY(Emaild::validAccountsCredentialPeerEvidence(evidence));
        QString error;
        auto invalid = evidence;
        ++invalid.socketUid;
        QVERIFY(!Emaild::validAccountsCredentialPeerEvidence(invalid, &error));
        QCOMPARE(error, QStringLiteral("server-uid-mismatch"));
        invalid = evidence;
        ++invalid.accountsBusOwnerPid;
        QVERIFY(!Emaild::validAccountsCredentialPeerEvidence(invalid, &error));
        QCOMPARE(error, QStringLiteral("server-owner-mismatch"));
        invalid = evidence;
        invalid.expectedExecutableOwnedByRoot = false;
        QVERIFY(!Emaild::validAccountsCredentialPeerEvidence(invalid, &error));
        QCOMPARE(error, QStringLiteral("server-executable-mismatch"));
        invalid = evidence;
        invalid.executableIdentityMatches = false;
        QVERIFY(!Emaild::validAccountsCredentialPeerEvidence(invalid, &error));
        QCOMPARE(error, QStringLiteral("server-executable-mismatch"));
        invalid = evidence;
        invalid.userUnit = QStringLiteral("other.service");
        QVERIFY(!Emaild::validAccountsCredentialPeerEvidence(invalid, &error));
        QCOMPARE(error, QStringLiteral("server-unit-mismatch"));
        invalid = evidence;
        invalid.unitControlGroup += QStringLiteral("/old");
        QVERIFY(!Emaild::validAccountsCredentialPeerEvidence(invalid, &error));
        QCOMPARE(error, QStringLiteral("server-cgroup-mismatch"));
        invalid = evidence;
        invalid.invocationId.fill('\0');
        QVERIFY(!Emaild::validAccountsCredentialPeerEvidence(invalid, &error));
        QCOMPARE(error, QStringLiteral("server-generation-mismatch"));
    }

    void protocolIsExactBoundedAndSecretFree()
    {
        Fixture fixture;
        QCOMPARE(Lease::protocolVersion, qint64(2));
        QCOMPARE(QString::fromLatin1(Lease::defaultSocketName),
                 QStringLiteral("accountsd-email-credential-v2.sock"));
        const auto encoded = Lease::encodeRequest(fixture.request);
        QVERIFY(!encoded.isEmpty());
        QVERIFY(!encoded.contains(fixture.secret));
        QVERIFY(!encoded.contains(fixture.pin));
        Lease::Request decoded;
        QVERIFY(Lease::decodeRequest(encoded, decoded));
        QCOMPARE(decoded.bindingGeneration, quint64(7));

        auto map = QCborValue::fromCbor(encoded).toMap();
        map.insert(QStringLiteral("password"), fixture.secret);
        QVERIFY(!Lease::decodeRequest(QCborValue(map).toCbor(), decoded));
        auto wrongRole = fixture.request;
        wrongRole.role = QStringLiteral("refresh-token");
        QVERIFY(Lease::encodeRequest(wrongRole).isEmpty());
        auto wrongChallenge = fixture.request;
        wrongChallenge.challenge.chop(1);
        QVERIFY(Lease::encodeRequest(wrongChallenge).isEmpty());
        map = QCborValue::fromCbor(encoded).toMap();
        map.insert(QStringLiteral("version"), 1);
        QVERIFY(!Lease::decodeRequest(QCborValue(map).toCbor(), decoded));

        QByteArray oversized(4, '\0');
        qToBigEndian<quint32>(Lease::maximumFrameBytes + 1, oversized.data());
        QByteArray payload;
        QCOMPARE(Lease::takeFrame(oversized, payload), Lease::FrameState::Invalid);
    }

    void grantedEndpointIsExactCanonicalAndClosed()
    {
        Fixture fixture;
        QVERIFY(validAccountSnapshot(fixture.snapshot));
        auto result = resolveEmailCredentialLease(fixture.snapshot, *fixture.vault,
                                                  fixture.request);
        QVERIFY(result.granted);
        QCOMPARE(result.lease.endpoint.protocol, QStringLiteral("imap"));
        QCOMPARE(result.lease.endpoint.host, QStringLiteral("imap.mail.yahoo.com"));
        QCOMPARE(result.lease.endpoint.port, quint16(993));
        QCOMPARE(result.lease.endpoint.transportSecurity, QStringLiteral("tls"));
        QVERIFY(result.lease.endpoint.certificateSha256.isEmpty());
        QCOMPARE(Lease::canonicalEndpointAuthority(result.lease.endpoint,
                                                    result.lease.role),
                 result.lease.audience);

        auto payload = Lease::encodeGranted(result.lease);
        QVERIFY(!payload.isEmpty());
        QVERIFY(payload.contains(fixture.secret));
        QVERIFY(!payload.contains(fixture.pin));
        Lease::Granted decoded;
        QVERIFY(Lease::decodeGranted(payload, decoded));
        QCOMPARE(decoded.endpoint.protocol, result.lease.endpoint.protocol);
        QCOMPARE(decoded.endpoint.host, result.lease.endpoint.host);
        QCOMPARE(decoded.endpoint.port, result.lease.endpoint.port);
        QCOMPARE(decoded.endpoint.transportSecurity,
                 result.lease.endpoint.transportSecurity);
        QVERIFY(decoded.endpoint.certificateSha256.isEmpty());
        decoded.secret.fill('\0');

        auto outer = QCborValue::fromCbor(payload).toMap();
        outer.insert(QStringLiteral("refreshToken"), QByteArrayLiteral("REFRESH_SENTINEL"));
        QVERIFY(!Lease::decodeGranted(QCborValue(outer).toCbor(), decoded));
        QVERIFY(decoded.secret.isEmpty());
        QVERIFY(decoded.endpoint.certificateSha256.isEmpty());
        outer = QCborValue::fromCbor(payload).toMap();
        auto endpoint = outer.value(QStringLiteral("endpoint")).toMap();
        endpoint.insert(QStringLiteral("authentication"), QStringLiteral("PLAIN"));
        outer.insert(QStringLiteral("endpoint"), endpoint);
        QVERIFY(!Lease::decodeGranted(QCborValue(outer).toCbor(), decoded));

        const auto rejectsEndpoint = [&](const QString &key, const QCborValue &value) {
            auto candidate = QCborValue::fromCbor(payload).toMap();
            auto changed = candidate.value(QStringLiteral("endpoint")).toMap();
            changed.insert(key, value);
            candidate.insert(QStringLiteral("endpoint"), changed);
            Lease::Granted rejected;
            QVERIFY(!Lease::decodeGranted(QCborValue(candidate).toCbor(), rejected));
        };
        rejectsEndpoint(QStringLiteral("protocol"), QStringLiteral("smtp"));
        rejectsEndpoint(QStringLiteral("host"), QStringLiteral("IMAP.mail.yahoo.com"));
        rejectsEndpoint(QStringLiteral("port"), qint64(0));
        rejectsEndpoint(QStringLiteral("port"), qint64(65536));
        rejectsEndpoint(QStringLiteral("transportSecurity"), QStringLiteral("opportunistic"));
        rejectsEndpoint(QStringLiteral("certificateSha256"), QByteArray(31, 'P'));
        rejectsEndpoint(QStringLiteral("certificateSha256"), fixture.pin);

        auto wrongAudience = result.lease;
        wrongAudience.audience = QStringLiteral("imaps://other.example.test:993");
        QVERIFY(Lease::encodeGranted(wrongAudience).isEmpty());
        auto apiGrant = result.lease;
        apiGrant.role = QStringLiteral("api");
        QVERIFY(Lease::encodeGranted(apiGrant).isEmpty());
        result.lease.secret.fill('\0');

        fixture.useRole(QStringLiteral("outgoing"));
        result = resolveEmailCredentialLease(fixture.snapshot, *fixture.vault,
                                             fixture.request);
        QVERIFY(result.granted);
        QCOMPARE(result.lease.endpoint.protocol, QStringLiteral("smtp"));
        QCOMPARE(result.lease.endpoint.host, QStringLiteral("smtp.mail.yahoo.com"));
        QCOMPARE(result.lease.endpoint.port, quint16(465));
        QCOMPARE(result.lease.endpoint.transportSecurity, QStringLiteral("tls"));
        QVERIFY(result.lease.endpoint.certificateSha256.isEmpty());
        result.lease.secret.fill('\0');
    }

    void resolverRequiresExactActiveReceiptRoleAndGeneration()
    {
        Fixture fixture;
        QVERIFY(validAccountSnapshot(fixture.snapshot));
        auto result = resolveEmailCredentialLease(fixture.snapshot, *fixture.vault,
                                                  fixture.request);
        QVERIFY(result.granted);
        QCOMPARE(result.lease.secret, fixture.secret);
        QCOMPARE(result.lease.role, QStringLiteral("incoming"));
        QCOMPARE(fixture.vault->reads, 1);
        result.lease.secret.fill('\0');

        auto request = fixture.request;
        request.bindingReceipt = id();
        auto denied = resolveEmailCredentialLease(fixture.snapshot, *fixture.vault,
                                                   request);
        QVERIFY(!denied.granted);
        QCOMPARE(denied.lease.requestId, request.requestId);
        request = fixture.request;
        ++request.bindingGeneration;
        denied = resolveEmailCredentialLease(fixture.snapshot, *fixture.vault,
                                              request);
        QVERIFY(!denied.granted);
        QCOMPARE(denied.lease.requestId, request.requestId);
        request = fixture.request;
        request.role = QStringLiteral("refresh-token");
        QVERIFY(!resolveEmailCredentialLease(fixture.snapshot, *fixture.vault,
                                             request).granted);
        request = fixture.request;
        request.role = QStringLiteral("api");
        const auto api = resolveEmailCredentialLease(fixture.snapshot, *fixture.vault,
                                                     request);
        QVERIFY(!api.granted);
        QCOMPARE(api.errorCode, QStringLiteral("api-lease-unavailable"));
        fixture.snapshot.emailConsumerBindings[0].activationState =
            QStringLiteral("pause-unconfirmed");
        fixture.snapshot.emailConsumerBindings[0].backgroundEnabled = false;
        QVERIFY(validAccountSnapshot(fixture.snapshot));
        QVERIFY(!resolveEmailCredentialLease(fixture.snapshot, *fixture.vault,
                                             fixture.request).granted);
        // Every rejected variant above is denied before Secret Service. Only
        // the initial exact request is allowed to read the credential.
        QCOMPARE(fixture.vault->reads, 1);
    }

    void protonBridgeLeaseCarriesOnlyItsExactStoredPin()
    {
        Fixture fixture;
        fixture.makeProtonBridge();
        QVERIFY(validAccountSnapshot(fixture.snapshot));

        auto incoming = resolveEmailCredentialLease(
            fixture.snapshot, *fixture.vault, fixture.request);
        QVERIFY(incoming.granted);
        QCOMPARE(incoming.lease.endpoint.protocol, QStringLiteral("imap"));
        QCOMPARE(incoming.lease.endpoint.host, QStringLiteral("127.0.0.1"));
        QCOMPARE(incoming.lease.endpoint.port, quint16(1143));
        QCOMPARE(incoming.lease.endpoint.transportSecurity,
                 QStringLiteral("starttls"));
        QCOMPARE(incoming.lease.endpoint.certificateSha256, fixture.pin);
        QVERIFY(emailCredentialLeaseStillAuthorized(fixture.snapshot,
                                                    incoming.lease));
        auto payload = Lease::encodeGranted(incoming.lease);
        QVERIFY(payload.contains(fixture.secret));
        QVERIFY(payload.contains(fixture.pin));
        Lease::Granted decoded;
        QVERIFY(Lease::decodeGranted(payload, decoded));
        QCOMPARE(decoded.endpoint.certificateSha256, fixture.pin);
        decoded.secret.fill('\0');

        const QByteArray replacementPin(32, 'Q');
        const auto replacementFingerprint = QString::fromLatin1(
            replacementPin.toHex());
        fixture.snapshot.serviceConnections[0].email->incoming.certificateSha256 =
            replacementFingerprint;
        fixture.snapshot.serviceConnections[0].email->outgoing.certificateSha256 =
            replacementFingerprint;
        QVERIFY(validAccountSnapshot(fixture.snapshot));
        QVERIFY(!emailCredentialLeaseStillAuthorized(fixture.snapshot,
                                                     incoming.lease));
        incoming.lease.secret.fill('\0');

        fixture.snapshot.serviceConnections[0].email->incoming.certificateSha256 =
            QString::fromLatin1(fixture.pin.toHex());
        fixture.snapshot.serviceConnections[0].email->outgoing.certificateSha256 =
            QString::fromLatin1(fixture.pin.toHex());
        fixture.useRole(QStringLiteral("outgoing"));
        auto outgoing = resolveEmailCredentialLease(
            fixture.snapshot, *fixture.vault, fixture.request);
        QVERIFY(outgoing.granted);
        QCOMPARE(outgoing.lease.endpoint.protocol, QStringLiteral("smtp"));
        QCOMPARE(outgoing.lease.endpoint.port, quint16(1025));
        QCOMPARE(outgoing.lease.endpoint.certificateSha256, fixture.pin);
        outgoing.lease.secret.fill('\0');

        fixture.vault->credential.refreshToken =
            QByteArrayLiteral("REFRESH_CREDENTIAL_SENTINEL");
        auto forbidden = resolveEmailCredentialLease(
            fixture.snapshot, *fixture.vault, fixture.request);
        QVERIFY(!forbidden.granted);
        QCOMPARE(forbidden.errorCode, QStringLiteral("credential-invalid"));
        QVERIFY(forbidden.lease.secret.isEmpty());
        QVERIFY(forbidden.lease.endpoint.certificateSha256.isEmpty());
    }

    void clientAcceptsOnlyRequestBoundDenials()
    {
        Fixture fixture;
        const auto matching = Lease::encodeDenied(
            {fixture.request.requestId, QStringLiteral("binding-unavailable")});
        const auto matchingError = Emaild::emailCredentialLeaseDenialError(
            matching, fixture.request.requestId);
        QVERIFY(matchingError.has_value());
        QCOMPARE(*matchingError, QStringLiteral("binding-unavailable"));

        const auto mismatched = Lease::encodeDenied(
            {id(), QStringLiteral("vault-locked")});
        const auto mismatchedError = Emaild::emailCredentialLeaseDenialError(
            mismatched, fixture.request.requestId);
        QVERIFY(mismatchedError.has_value());
        QCOMPARE(*mismatchedError, QStringLiteral("response-binding-mismatch"));
    }

    void apiLeaseConstrainedToProviderOrigins()
    {
        const QMap<QString, QString> origins{
            {"gmail-api", "gmail.googleapis.com"},
            {"microsoft-graph-mail", "graph.microsoft.com"},
            {"fastmail-jmap-mail", "api.fastmail.com"},
        };
        QVERIFY(!Lease::validEndpointDescriptor(Lease::mailApiEndpoint("imap"), "api"));
        for (auto it = origins.cbegin(); it != origins.cend(); ++it) {
            const auto endpoint = Lease::mailApiEndpoint(it.key());
            QCOMPARE(endpoint.host, it.value());
            QCOMPARE(endpoint.port, 443);
            QVERIFY(!Lease::validEndpointDescriptor(endpoint, "incoming"));
            Lease::Granted grant{id(), id(), "api", id(), 1, id(), "https://" + it.value(),
                                 "personal", endpoint, QDateTime::currentMSecsSinceEpoch() + 60000,
                                 QByteArray("synthetic-bearer")};
            Lease::Granted decoded;
            QVERIFY(Lease::decodeGranted(Lease::encodeGranted(grant), decoded));
            QCOMPARE(decoded.secret, grant.secret);
            QCOMPARE(decoded.endpoint, endpoint);
            grant.endpoint.host = "mail.example.test";
            grant.audience = "https://mail.example.test";
            QVERIFY(Lease::encodeGranted(grant).isEmpty());
            grant = decoded;
            grant.endpoint.port = 8443;
            QVERIFY(Lease::encodeGranted(grant).isEmpty());
            grant = decoded;
            grant.endpoint.transportSecurity = "starttls";
            QVERIFY(Lease::encodeGranted(grant).isEmpty());
            grant = decoded;
            grant.secret.append('\n');
            QVERIFY(Lease::encodeGranted(grant).isEmpty());
        }
    }

    void apiChannelValidatesDelayedCompletion()
    {
        Fixture fixture;
        fixture.makeFastmail();
        QVERIFY(validAccountSnapshot(fixture.snapshot));
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        QVERIFY(QFile::setPermissions(directory.path(), QFileDevice::ReadOwner
            | QFileDevice::WriteOwner | QFileDevice::ExeOwner));
        const auto socketPath = directory.filePath(QStringLiteral("lease.sock"));
        EmailCredentialLeaseServer server(
            socketPath, std::make_unique<FakeEvidenceProvider>(),
            [&fixture] { return fixture.snapshot; }, fixture.vault);
        QVERIFY(server.start());
        int attempts = 0;
        server.setApiLeaseHandler([&](const Lease::Request &request, EmailApiLeaseCompletion complete) {
            auto lease = prepareEmailApiLease(fixture.snapshot, request);
            if (!lease) return false;
            lease->expiresAtUnixMs = QDateTime::currentMSecsSinceEpoch() + 60000;
            lease->secret = QByteArrayLiteral("synthetic-token");
            QTimer::singleShot(0, &server, [&, complete, lease = *lease]() mutable {
                if (++attempts == 2)
                    lease.requestId = id();
                if (attempts == 3) {
                    auto &binding = fixture.snapshot.emailConsumerBindings[0];
                    binding.activationState = QStringLiteral("paused");
                    binding.backgroundEnabled = false;
                }
                complete({true, {}, std::move(lease)});
            });
            return true;
        });
        QByteArray payload;
        QVERIFY(exchange(socketPath, fixture.request, payload));
        Lease::Granted granted;
        QVERIFY(Lease::decodeGranted(payload, granted));
        QCOMPARE(granted.loginName, QStringLiteral("u-alice"));
        QCOMPARE(granted.secret, QByteArrayLiteral("synthetic-token"));
        QCOMPARE(granted.requestId, fixture.request.requestId);
        for (int i = 0; i < 2; ++i) {
            fixture.request.requestId = id();
            QVERIFY(exchange(socketPath, fixture.request, payload));
            Lease::Denied denied;
            QVERIFY(Lease::decodeDenied(payload, denied));
            QCOMPARE(denied.requestId, fixture.request.requestId);
            QCOMPARE(denied.errorCode, QStringLiteral("binding-changed"));
            QVERIFY(!payload.contains("synthetic-token"));
        }
        QCOMPARE(attempts, 3);
    }

    void unixChannelIsPrivateChallengeBoundAndReplaySafe()
    {
        Fixture fixture;
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        QVERIFY(QFile::setPermissions(directory.path(), QFileDevice::ReadOwner
            | QFileDevice::WriteOwner | QFileDevice::ExeOwner));
        struct stat directoryStatus {};
        const auto encodedDirectory = QFile::encodeName(directory.path());
        QVERIFY(::lstat(encodedDirectory.constData(), &directoryStatus) == 0);
        QCOMPARE(directoryStatus.st_mode & 0777, mode_t(0700));
        const auto socketPath = directory.filePath(QStringLiteral("lease.sock"));
        EmailCredentialLeaseServer server(
            socketPath, std::make_unique<FakeEvidenceProvider>(),
            [&fixture] { return fixture.snapshot; }, fixture.vault);
        QVERIFY(server.start());
        struct stat status {};
        const auto encodedPath = QFile::encodeName(socketPath);
        QVERIFY(::lstat(encodedPath.constData(), &status) == 0);
        QVERIFY(S_ISSOCK(status.st_mode));
        QCOMPARE(status.st_mode & 0777, mode_t(0600));

        auto request = fixture.request;
        QByteArray grantedPayload;
        QVERIFY(exchange(socketPath, request, grantedPayload));
        Lease::Granted granted;
        QVERIFY(Lease::decodeGranted(grantedPayload, granted));
        QCOMPARE(granted.secret, fixture.secret);
        QCOMPARE(granted.endpoint.protocol, QStringLiteral("imap"));
        QCOMPARE(granted.endpoint.host, QStringLiteral("imap.mail.yahoo.com"));
        QCOMPARE(granted.endpoint.port, quint16(993));
        QVERIFY(granted.endpoint.certificateSha256.isEmpty());
        granted.secret.fill('\0');

        QByteArray replayPayload;
        QVERIFY(exchange(socketPath, request, replayPayload));
        Lease::Denied denied;
        QVERIFY(Lease::decodeDenied(replayPayload, denied));
        QCOMPARE(denied.errorCode, QStringLiteral("replay-denied"));
        QCOMPARE(denied.requestId, request.requestId);

        auto wrongReceipt = fixture.request;
        wrongReceipt.requestId = id();
        wrongReceipt.bindingReceipt = id();
        QByteArray deniedPayload;
        QVERIFY(exchange(socketPath, wrongReceipt, deniedPayload));
        QVERIFY(Lease::decodeDenied(deniedPayload, denied));
        QCOMPARE(denied.errorCode, QStringLiteral("binding-unavailable"));
        QCOMPARE(denied.requestId, wrongReceipt.requestId);
    }

    void grantRevalidatesBindingAndPeerAfterVaultRead()
    {
        Fixture fixture;
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        QVERIFY(QFile::setPermissions(directory.path(), QFileDevice::ReadOwner
            | QFileDevice::WriteOwner | QFileDevice::ExeOwner));
        const auto socketPath = directory.filePath(QStringLiteral("lease.sock"));
        fixture.vault->readHook = [&fixture] {
            QMetaObject::invokeMethod(QCoreApplication::instance(), [&fixture] {
                fixture.snapshot.emailConsumerBindings[0].activationState =
                    QStringLiteral("pausing");
                fixture.snapshot.emailConsumerBindings[0].backgroundEnabled = false;
            }, Qt::BlockingQueuedConnection);
        };
        EmailCredentialLeaseServer server(
            socketPath, std::make_unique<FakeEvidenceProvider>(),
            [&fixture] { return fixture.snapshot; }, fixture.vault);
        QVERIFY(server.start());
        QByteArray payload;
        QVERIFY(exchange(socketPath, fixture.request, payload));
        Lease::Denied denied;
        QVERIFY(Lease::decodeDenied(payload, denied));
        QCOMPARE(denied.errorCode, QStringLiteral("binding-changed"));
        QCOMPARE(denied.requestId, fixture.request.requestId);
        QVERIFY(!payload.contains(fixture.secret));

        Fixture ownerFixture;
        const auto ownerSocketPath = directory.filePath(QStringLiteral("owner.sock"));
        auto provider = std::make_unique<FakeEvidenceProvider>();
        provider->replaceOwnerAfterAccept = true;
        auto *providerPointer = provider.get();
        EmailCredentialLeaseServer ownerServer(
            ownerSocketPath, std::move(provider),
            [&ownerFixture] { return ownerFixture.snapshot; }, ownerFixture.vault);
        QVERIFY(ownerServer.start());
        payload.clear();
        QVERIFY(exchange(ownerSocketPath, ownerFixture.request, payload));
        QVERIFY(Lease::decodeDenied(payload, denied));
        QCOMPARE(denied.errorCode, QStringLiteral("peer-changed"));
        QCOMPARE(denied.requestId, ownerFixture.request.requestId);
        QVERIFY(providerPointer->calls >= 2);
        QVERIFY(!payload.contains(ownerFixture.secret));

        Fixture pinFixture;
        pinFixture.makeProtonBridge();
        const auto pinSocketPath = directory.filePath(QStringLiteral("pin.sock"));
        const QByteArray replacementPin(32, 'Q');
        pinFixture.vault->readHook = [&pinFixture, replacementPin] {
            QMetaObject::invokeMethod(QCoreApplication::instance(),
                [&pinFixture, replacementPin] {
                    const auto fingerprint = QString::fromLatin1(
                        replacementPin.toHex());
                    pinFixture.snapshot.serviceConnections[0]
                        .email->incoming.certificateSha256 = fingerprint;
                    pinFixture.snapshot.serviceConnections[0]
                        .email->outgoing.certificateSha256 = fingerprint;
                }, Qt::BlockingQueuedConnection);
        };
        EmailCredentialLeaseServer pinServer(
            pinSocketPath, std::make_unique<FakeEvidenceProvider>(),
            [&pinFixture] { return pinFixture.snapshot; }, pinFixture.vault);
        QVERIFY(pinServer.start());
        payload.clear();
        QVERIFY(exchange(pinSocketPath, pinFixture.request, payload));
        QVERIFY(Lease::decodeDenied(payload, denied));
        QCOMPARE(denied.errorCode, QStringLiteral("binding-changed"));
        QCOMPARE(denied.requestId, pinFixture.request.requestId);
        QVERIFY(!payload.contains(pinFixture.secret));
        QVERIFY(!payload.contains(pinFixture.pin));
        QVERIFY(!payload.contains(replacementPin));
    }

    void emaildSecretContainerIsMoveOnlyAndExplicitlyZeroizable()
    {
        static_assert(!std::is_copy_constructible_v<Emaild::SecureLeaseBytes>);
        static_assert(!std::is_copy_constructible_v<Emaild::EmailCredentialLeaseResult>);
        Emaild::SecureLeaseBytes bytes(QByteArrayLiteral("PRIVATE_LEASE_SENTINEL"));
        QVERIFY(!bytes.isEmpty());
        Emaild::SecureLeaseBytes moved(std::move(bytes));
        moved.clear();
        QVERIFY(moved.isEmpty());
    }
};

QTEST_MAIN(EmailCredentialLeaseTest)
#include "email_credential_lease_test.moc"
